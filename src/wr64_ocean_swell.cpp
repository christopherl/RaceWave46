#include "recomp.h"
#include "wr64_scenery_detail.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "../lib/rt64/src/common/rt64_wr64_ocean_field.h"
#include "../lib/rt64/src/common/rt64_wr64_ocean_surf.h"
#include "../lib/rt64/src/common/rt64_wr64_sea_floor.h"

// A real sea for each course that is selected. The game keeps its water as one grid of
// heights and vertical speeds, which it draws and floats everything on. Before
// each of its steps the ocean is taken out again, so the game still simulates
// the wakes and splashes of the riders itself; afterwards the ocean, one step
// further, is put back underneath them.
std::atomic_bool wr64OceanSwellEnabled{ false };
// Marine Fortress keeps its own waves, with a storm on top of them.
std::atomic_bool wr64MarineStormEnabled{ false };
// The other courses, one bit for each.
std::atomic<uint32_t> wr64OceanCourses{ 0 };

namespace {
constexpr uint32_t Mask = 0x007FFFFF, Grid = 0x00162420;
constexpr float StepSeconds = 1.0f / 20.0f; // The game simulates its water 20 times a second.
constexpr float RampSteps = 40.0f;
constexpr int32_t DolphinPark = 0, MarineFortress = 3;

struct Ocean {
    std::unique_ptr<RT64::Wr64Ocean> sea;
    std::vector<int16_t> height, speed; // Exactly what the grid contains of it.
    std::array<uint32_t, 14> coast{}; // What the known coast was made from.
    int32_t course = -1; // The one the sea was made for.
    float level = 0.0f;
    bool placed = false;
};
Ocean ocean;

int32_t word(const uint8_t *rdram, uint32_t address) {
    int32_t value;
    std::memcpy(&value, rdram + (address & Mask), sizeof(value));
    return value;
}
// Recompiled RDRAM stores native aligned words in host byte order.
int16_t &half(uint8_t *rdram, uint32_t offset) {
    return *reinterpret_cast<int16_t *>(rdram + ((Grid + offset) ^ 2U));
}
float real(const uint8_t *rdram, uint32_t address) {
    float value;
    std::memcpy(&value, rdram + (address & Mask), sizeof(value));
    return value;
}
bool wanted(const uint8_t *rdram) {
    const int32_t course = word(rdram, 0x800D8170);
    return (course == DolphinPark && wr64OceanSwellEnabled.load(std::memory_order_relaxed)) ||
        (course == MarineFortress && wr64MarineStormEnabled.load(std::memory_order_relaxed)) ||
        (course >= 0 && course < 9 && course != DolphinPark && course != MarineFortress &&
            (wr64OceanCourses.load(std::memory_order_relaxed) >> course & 1U) != 0);
}
int16_t added(int16_t &value, float amount) {
    const int32_t before = value;
    value = int16_t(std::clamp(before + int32_t(std::lround(amount)), -32000, 32000));
    return int16_t(std::clamp(int32_t(value) - before, -32768, 32767));
}
// Reads the beaches from the course's collision mesh, once per course.
void findCoast(const uint8_t *rdram) {
    std::array<uint32_t, 14> now{};
    now[0] = uint32_t(word(rdram, 0x80192458)); // Tide.
    constexpr uint32_t header[] = { 0x801C3B44, 0x801C3B4C, 0x801C3B50, 0x801C3B58, 0x801C3B7C, 0x801C3B80, 0x801C3B84 };
    for (size_t i = 0; i < 7; ++i) now[i + 1] = uint32_t(word(rdram, header[i]));
    const RT64::Wr64SeaFloor floor(rdram);
    if (!floor.valid()) return;
    for (uint32_t i = 0; i < 6; ++i) now[i + 8] = uint32_t(word(rdram, now[7] + i * 64));
    if (now == ocean.coast) return;
    // Only the tide moved: the ground is still the same.
    const bool same = std::equal(now.begin() + 1, now.end(), ocean.coast.begin() + 1);
    ocean.coast = now;
    if (same) { ocean.sea->tide(float(int32_t(now[0]))); return; }
    ocean.sea->coast([&](float x, float z) { return floor.height(x, z); }, float(int32_t(now[0])),
        float(int32_t(now[1])) + float(now[2]) * 0.5f, float(int32_t(now[3])) + float(now[4]) * 0.5f);
}
// The game keeps its buoys and the unseen marks its rivals steer by in one
// table, each naming the next.
std::vector<std::array<float, 2>> findRoute(const uint8_t *rdram) {
    constexpr uint32_t Marks = 0x801AEE20, MarkBytes = 0x104, NextMark = 0xAC;
    std::vector<std::array<float, 2>> corners;
    const int32_t count = word(rdram, 0x801BB120);
    if (count < 3 || count > 64) return corners;
    int32_t at = 0;
    for (int32_t guard = 0; guard < count; ++guard) {
        const uint32_t mark = Marks + uint32_t(at) * MarkBytes;
        const float x = real(rdram, mark), z = real(rdram, mark + 8);
        if (!(std::fabs(x) < 30000.0f && std::fabs(z) < 30000.0f)) return {};
        corners.push_back({ x, z });
        at = word(rdram, mark + NextMark);
        if (at == 0) return corners;
        if (at < 0 || at >= count) return {};
    }
    return {};
}
int16_t less(int32_t value, int32_t amount) { return int16_t(std::clamp(value - amount, -32768, 32767)); }
}

// The game has just filled the grid anew for a course.
extern "C" void wr64_ocean_swell_reset() {
    ocean.placed = false;
    ocean.level = 0.0f;
    ocean.coast = {};
    if (ocean.sea) ocean.sea->restart();
    RT64::wr64PublishOceanFoam({});
    std::fill(ocean.height.begin(), ocean.height.end(), int16_t(0));
}

extern "C" void wr64_ocean_swell_before_step(uint8_t *rdram) {
    if (!ocean.placed) return;
    for (uint32_t cell = 0; cell < RT64::Wr64OceanSwell::Cells; ++cell) {
        int16_t &height = half(rdram, cell * 4), &speed = half(rdram, cell * 4 + 2);
        height = less(height, ocean.height[cell]);
        speed = less(speed, ocean.speed[cell]);
    }
    ocean.placed = false;
}

// view 1 is the second player's part of the same step.
extern "C" void wr64_ocean_swell_after_step(uint8_t *rdram, uint32_t view) {
    if (view == 0) wr64::scenery_detail::step(rdram);
    const bool on = wanted(rdram);
    static std::vector<float> surge; // The crater's, also without a sea.
    static bool surging = false;
    if (view == 0) surging = wr64::scenery_detail::surge(surge);
    RT64::wr64OceanWavesAuthored.store(surging || (on && word(rdram, 0x800D8170) != MarineFortress), std::memory_order_relaxed);
    if (!on && ocean.level <= 0.0f && !surging) return;
    if (surging) for (auto *cells : { &ocean.height, &ocean.speed }) cells->resize(RT64::Wr64OceanSwell::Cells);
    if (const int32_t course = word(rdram, 0x800D8170); on && ocean.course != course) {
        ocean.course = course;
        ocean.coast = {};
        ocean.sea = std::make_unique<RT64::Wr64Ocean>(RT64::Wr64Ocean::of(uint32_t(course)));
        ocean.height.resize(RT64::Wr64Ocean::Cells);
        ocean.speed.resize(RT64::Wr64OceanSwell::Cells);
    }
    if (view == 0) {
        ocean.level = std::clamp(ocean.level + (on ? 1.0f : -1.0f) / RampSteps, 0.0f, 1.0f);
        const std::vector<float> *sea = nullptr;
        if (ocean.sea && (on || ocean.level > 0.0f)) {
            findCoast(rdram);
            ocean.sea->route(findRoute(rdram));
            sea = &ocean.sea->update(StepSeconds, real(rdram, 0x80192690 + 0x90), real(rdram, 0x80192690 + 0x98));
        }
        if (surging) {
            auto foam = std::make_shared<RT64::Wr64OceanFoam>();
            foam->cells.resize(RT64::Wr64OceanSwell::Cells);
            const auto &white = wr64::scenery_detail::surge_foam();
            for (size_t cell = 0; cell < foam->cells.size(); ++cell) foam->cells[cell] = uint8_t(std::lround(std::clamp(white[cell], 0.0f, 1.0f) * 255.0f));
            foam->wind = { 0.8f, 0.6f }; foam->drift = 26.0f;
            RT64::wr64PublishOceanFoam(std::move(foam));
        }
        else if (ocean.level > 0.0f) RT64::wr64PublishOceanFoam(ocean.sea->publishable());
        else RT64::wr64PublishOceanFoam({});
        const float scale = 256.0f * ocean.level * ocean.level * (3.0f - 2.0f * ocean.level);
        for (uint32_t cell = 0; cell < RT64::Wr64OceanSwell::Cells; ++cell) {
            const float target = (sea ? (*sea)[cell] * scale : 0.0f) + (surging ? surge[cell] * 256.0f : 0.0f);
            ocean.speed[cell] = int16_t(std::clamp(target - float(ocean.height[cell]), -32000.0f, 32000.0f));
            ocean.height[cell] = int16_t(std::clamp(target, -30000.0f, 30000.0f));
        }
    }
    for (uint32_t cell = 0; cell < RT64::Wr64OceanSwell::Cells; ++cell) {
        ocean.height[cell] = added(half(rdram, cell * 4), ocean.height[cell]);
        ocean.speed[cell] = added(half(rdram, cell * 4 + 2), ocean.speed[cell]);
    }
    ocean.placed = true;
}

// The game's own wave makers stay: each course has a few, placed where high
// waves belong, like those behind the ramp of Sunset Bay.
extern "C" uint32_t wr64_ocean_swell_makers(const uint8_t *rdram, uint32_t count) {
    if (ocean.sea && count <= 8) {
        std::vector<std::array<float, 2>> places;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t maker = 0x801BFB70 + i * 0x40; // A line of cells: start, step, number.
            const float half = float(word(rdram, maker + 0x1C)) * 0.5f;
            places.push_back({ real(rdram, maker) + real(rdram, maker + 0x8) * half, real(rdram, maker + 0x4) + real(rdram, maker + 0xC) * half });
        }
        ocean.sea->keepClear(std::move(places));
    }
    return count;
}
