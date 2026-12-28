#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Sun glitter, glowing crests and lasting foam on top of Water Detail.
    inline Wr64PerCourse<bool> wr64WaterEffects{true};

    // Hull state copied from the game once per native frame. Purely visual:
    // nothing is ever written back.
    struct Wr64WakeBoat {
        float x = 0.0f, z = 0.0f;
        float speed = 0.0f;
        bool contact = false;
    };
    struct Wr64WakeSnapshot {
        std::array<Wr64WakeBoat, 4> boats{};
        uint32_t count = 0;
        uint32_t course = UINT32_MAX;
    };

    // USA revision 1: boat records at 80192690, 0x1718 bytes each. The hull
    // box stores its rear corners at 0x90 and 0xD0.
    inline Wr64WakeSnapshot wr64ReadWake(const uint8_t *ram, size_t size, uint32_t course) {
        Wr64WakeSnapshot result;
        result.course = course;
        constexpr size_t base = 0x192690, stride = 0x1718;
        if (!ram || size < 0x1982F4 || size < base + stride * 4) return result;
        auto word = [&](size_t a) { uint32_t v; std::memcpy(&v, ram + a, 4); return v; };
        auto real = [&](size_t a) { float v; std::memcpy(&v, ram + a, 4); return v; };
        const uint32_t count = word(0x1982F0);
        if (count > 4) return result;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t boat = base + i * stride;
            auto &out = result.boats[i];
            out.x = (real(boat + 0x90) + real(boat + 0xD0)) * 0.5f;
            out.z = (real(boat + 0x98) + real(boat + 0xD8)) * 0.5f;
            out.speed = real(boat + 0xB90);
            const uint32_t contacts = word(boat + 0xC78);
            out.contact = contacts > 0 && contacts < 64;
            if (!std::isfinite(out.x) || !std::isfinite(out.z) || !std::isfinite(out.speed) ||
                std::abs(out.x) > 60000.0f || std::abs(out.z) > 60000.0f) out = {};
        }
        result.count = count;
        return result;
    }

    // Foam in world space: wakes that fade over several seconds, and the line
    // where the course geometry meets the calm water level. The map repeats
    // every 16384 units, which is far beyond the visible part.
    class Wr64WaterFoamMap {
    public:
        static constexpr int Cells = 1024;
        static constexpr float CellSize = 16.0f;
        static constexpr int Window = 224; // Must match WR64_FOAM_WINDOW.
        static constexpr float WakeSeconds = 7.0f;
        static constexpr float ShoreReach = 112.0f;
        static constexpr size_t PackedBytes = size_t(Window) * Window;
        static constexpr uint32_t TrianglesPerFrame = 4000;

    private:
        std::vector<uint8_t> wake_, shore_;
        std::unordered_set<uint64_t> seen_;
        std::array<Wr64WakeBoat, 4> newest_{}, older_{};
        std::array<bool, 4> newestValid_{}, olderValid_{};
        uint32_t course_ = UINT32_MAX, budget_ = 0;
        float level_ = 0.0f, fade_ = 0.0f;
        bool levelValid_ = false, wakeUsed_ = false, shoreUsed_ = false;

        static size_t index(int x, int z) { return size_t(z & (Cells - 1)) * Cells + size_t(x & (Cells - 1)); }

        void stamp(std::vector<uint8_t> &map, float ax, float az, float bx, float bz, float reach, float a0, float a1) {
            const float dx = bx - ax, dz = bz - az, square = dx * dx + dz * dz;
            if (!std::isfinite(square)) return;
            const int x0 = int(std::floor((std::min(ax, bx) - reach) / CellSize)), x1 = int(std::floor((std::max(ax, bx) + reach) / CellSize));
            const int z0 = int(std::floor((std::min(az, bz) - reach) / CellSize)), z1 = int(std::floor((std::max(az, bz) + reach) / CellSize));
            if (x1 - x0 >= Cells || z1 - z0 >= Cells) return;
            for (int z = z0; z <= z1; ++z) {
                const float pz = (float(z) + 0.5f) * CellSize - az;
                for (int x = x0; x <= x1; ++x) {
                    const float px = (float(x) + 0.5f) * CellSize - ax;
                    const float t = square > 1e-6f ? std::clamp((px * dx + pz * dz) / square, 0.0f, 1.0f) : 0.0f;
                    const float ex = px - dx * t, ez = pz - dz * t, distance = std::sqrt(ex * ex + ez * ez);
                    if (distance >= reach) continue;
                    const float value = (1.0f - distance / reach) * (a0 + (a1 - a0) * t) * 255.0f;
                    uint8_t &cell = map[index(x, z)];
                    cell = std::max(cell, uint8_t(std::clamp(value, 0.0f, 255.0f)));
                }
            }
        }

    public:
        // Once per native frame, in order. Seconds is zero while paused.
        void advance(const Wr64WakeSnapshot &wake, float seconds, bool levelValid, float level) {
            if (wake_.empty()) { wake_.resize(size_t(Cells) * Cells); shore_.resize(size_t(Cells) * Cells); }
            budget_ = TrianglesPerFrame;
            const bool newCourse = wake.course != course_;
            if (newCourse) {
                if (wakeUsed_) std::fill(wake_.begin(), wake_.end(), uint8_t(0));
                wakeUsed_ = false;
                newestValid_ = {}; olderValid_ = {};
                course_ = wake.course;
            }
            levelValid = levelValid && std::isfinite(level);
            // Tides move the shoreline; follow them in small steps.
            if (newCourse || levelValid != levelValid_ || (levelValid && std::abs(level - level_) > 4.0f)) {
                if (shoreUsed_) std::fill(shore_.begin(), shore_.end(), uint8_t(0));
                shoreUsed_ = false;
                seen_.clear();
                level_ = level; levelValid_ = levelValid;
            }
            if (!(seconds > 0.0f)) return;
            if (wakeUsed_) {
                fade_ += seconds * 255.0f / WakeSeconds;
                const uint8_t step = uint8_t(std::min(fade_, 255.0f));
                fade_ -= float(step);
                if (step) for (uint8_t &cell : wake_) cell = cell > step ? uint8_t(cell - step) : uint8_t(0);
            }
            for (uint32_t i = 0; i < 4; ++i) {
                const bool valid = i < wake.count;
                // One frame behind the simulation, because presentations are
                // interpolated toward it and foam must not lead the hull.
                if (newestValid_[i] && olderValid_[i]) {
                    const auto &a = older_[i], &b = newest_[i];
                    const float dx = b.x - a.x, dz = b.z - a.z, square = dx * dx + dz * dz;
                    if (a.contact && b.contact && square > 1.0f && square < 400.0f * 400.0f) {
                        auto amount = [](float speed) { return std::clamp((speed - 4.0f) / 26.0f, 0.0f, 1.0f); };
                        stamp(wake_, a.x, a.z, b.x, b.z, 44.0f, amount(a.speed), amount(b.speed));
                        wakeUsed_ = true;
                    }
                }
                older_[i] = newest_[i]; olderValid_[i] = newestValid_[i];
                newest_[i] = valid ? wake.boats[i] : Wr64WakeBoat{}; newestValid_[i] = valid;
            }
        }

        // True when the caller should pass this draw's triangles to shore().
        bool wantsShore(uint64_t key, uint32_t triangles) {
            if (!levelValid_ || shore_.empty() || triangles > budget_) return false;
            if (!seen_.insert(key).second) return false;
            budget_ -= triangles;
            return true;
        }

        void shore(const std::array<std::array<float, 3>, 3> &v) {
            std::array<std::array<float, 2>, 3> hit{};
            int hits = 0;
            for (int i = 0; i < 3; ++i) {
                const auto &a = v[i], &b = v[(i + 1) % 3];
                const float da = a[1] - level_, db = b[1] - level_;
                if (!std::isfinite(da) || !std::isfinite(db)) return;
                if ((da < 0.0f) == (db < 0.0f)) continue;
                const float t = da / (da - db);
                hit[hits++] = { a[0] + (b[0] - a[0]) * t, a[2] + (b[2] - a[2]) * t };
            }
            if (hits != 2) return;
            stamp(shore_, hit[0][0], hit[0][1], hit[1][0], hit[1][1], ShoreReach, 1.0f, 1.0f);
            shoreUsed_ = true;
        }

        bool used() const { return wakeUsed_ || shoreUsed_; }

        // Writes the part ahead of the camera, wake in the low and shore in
        // the high four bits, and returns the first cell of that part.
        std::array<int, 2> pack(uint8_t *out, float cameraX, float cameraZ, float forwardX, float forwardZ) const {
            const float ahead = float(Window) * CellSize * 0.36f;
            const int ox = int(std::floor((cameraX + forwardX * ahead) / CellSize)) - Window / 2;
            const int oz = int(std::floor((cameraZ + forwardZ * ahead) / CellSize)) - Window / 2;
            for (int z = 0; z < Window; ++z) {
                const uint8_t *wake = wake_.data() + index(0, oz + z), *shore = shore_.data() + index(0, oz + z);
                for (int x = 0; x < Window; ++x) {
                    const size_t c = size_t((ox + x) & (Cells - 1));
                    out[z * Window + x] = uint8_t((wake[c] >> 4) | (shore[c] & 0xF0));
                }
            }
            return { ox, oz };
        }
    };
}
