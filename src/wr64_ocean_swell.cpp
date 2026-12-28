#include "recomp.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "../lib/rt64/src/common/rt64_wr64_ocean_swell.h"

// Trial: a real ocean for Dolphin Park. The game keeps its water as one grid of
// heights and vertical speeds, which it draws and floats everything on. Before
// each of its steps the ocean is taken out again, so the game still simulates
// the wakes and splashes of the riders itself; afterwards the ocean, one step
// further, is put back underneath them.
std::atomic_bool wr64OceanSwellEnabled{ false };

namespace {
constexpr uint32_t Mask = 0x007FFFFF, Grid = 0x00162420;
constexpr double StepSeconds = 1.0 / 20.0; // The game simulates its water 20 times a second.
constexpr float RampSteps = 40.0f;

struct Ocean {
    std::unique_ptr<RT64::Wr64OceanSwell> swell;
    std::vector<int16_t> height, speed; // Exactly what the grid contains of it.
    double seconds = 0.0;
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
bool wanted(const uint8_t *rdram) {
    return wr64OceanSwellEnabled.load(std::memory_order_relaxed) && word(rdram, 0x800D8170) == 0;
}
int16_t added(int16_t &value, float amount) {
    const int32_t before = value;
    value = int16_t(std::clamp(before + int32_t(std::lround(amount)), -32000, 32000));
    return int16_t(std::clamp(int32_t(value) - before, -32768, 32767));
}
int16_t less(int32_t value, int32_t amount) { return int16_t(std::clamp(value - amount, -32768, 32767)); }
}

// The game has just filled the grid anew for a course.
extern "C" void wr64_ocean_swell_reset() {
    ocean.placed = false;
    ocean.level = 0.0f;
    ocean.seconds = 0.0;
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
    const bool on = wanted(rdram);
    if (!on && ocean.level <= 0.0f) return;
    if (!ocean.swell) {
        ocean.swell = std::make_unique<RT64::Wr64OceanSwell>();
        ocean.height.resize(RT64::Wr64OceanSwell::Cells);
        ocean.speed.resize(RT64::Wr64OceanSwell::Cells);
    }
    if (view == 0) {
        ocean.level = std::clamp(ocean.level + (on ? 1.0f : -1.0f) / RampSteps, 0.0f, 1.0f);
        ocean.seconds += StepSeconds;
        const auto &sea = ocean.swell->update(ocean.seconds);
        const float scale = 256.0f * ocean.level * ocean.level * (3.0f - 2.0f * ocean.level);
        for (uint32_t cell = 0; cell < RT64::Wr64OceanSwell::Cells; ++cell) {
            const float target = sea[cell] * scale;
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

// The course's own swell makers rest while the ocean replaces them.
extern "C" uint32_t wr64_ocean_swell_makers(const uint8_t *rdram, uint32_t count) {
    return wanted(rdram) ? 0 : count;
}
