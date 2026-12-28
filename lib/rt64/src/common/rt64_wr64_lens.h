#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace RT64 {
    // Finds landings that throw water at the camera. A craft that slaps down is
    // stopped by the water at once; one that dives in keeps sinking.
    class Wr64LandingWatch {
    public:
        static constexpr int LongEnough = 6; // Game steps in the air, 20 per second.
        static constexpr float FastEnough = 10.5f, Soft = 8.5f, Hard = 20.0f; // Units per step.

        void reset() { *this = Wr64LandingWatch(); }

        // One game step. Returns zero, or how hard the landing was up to one.
        float step(float height, int contacts) {
            if (!std::isfinite(height)) { reset(); return 0.0f; }
            const float speed = known_ ? height - height_ : 0.0f;
            // Placed somewhere else, not moved.
            if (std::fabs(speed) > 150.0f) { reset(); height_ = height; known_ = true; return 0.0f; }
            height_ = height; known_ = true;
            if (contacts == 0) {
                ++air_; since_ = -1;
                return 0.0f;
            }
            if (air_ > 0) {
                since_ = air_ >= LongEnough && -speed >= FastEnough ? 0 : -1;
                fall_ = speed; air_ = 0;
                return 0.0f;
            }
            if (since_ < 0 || ++since_ < 2) return 0.0f;
            since_ = -1;
            const float t = std::clamp((speed - fall_ - Soft) / (Hard - Soft), 0.0f, 1.0f);
            return t > 0.0f ? 0.35f + 0.65f * t : 0.0f;
        }

    private:
        float height_ = 0.0f, fall_ = 0.0f;
        int air_ = 0, since_ = -1;
        bool known_ = false;
    };

    struct Wr64LensState { float age = 0.0f, strength = 0.0f, seed = 0.0f; };

    inline constexpr float Wr64LensSeconds = 3.2f;
    inline std::atomic_bool wr64LensSetting{ true };
    // Strength in the low 8 bits, a count above it, milliseconds in the rest.
    inline std::atomic<uint64_t> wr64LensSplash{ 0 };

    inline uint64_t wr64LensClock() {
        using namespace std::chrono;
        return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count()) & 0xFFFFFFFFFFULL;
    }

    inline void setWr64Lens(bool enabled) { wr64LensSetting.store(enabled, std::memory_order_relaxed); }

    // now: milliseconds of wr64LensClock.
    inline void wr64SplashLens(float strength, uint64_t now) {
        const uint64_t count = ((wr64LensSplash.load(std::memory_order_relaxed) >> 8) + 1) & 0xFFFF;
        wr64LensSplash.store((now << 24) | (count << 8) | uint64_t(std::clamp(strength, 0.0f, 1.0f) * 255.0f), std::memory_order_relaxed);
    }

    inline Wr64LensState wr64LensState(uint64_t now) {
        const uint64_t packed = wr64LensSplash.load(std::memory_order_relaxed);
        Wr64LensState state;
        if (!wr64LensSetting.load(std::memory_order_relaxed) || (packed & 0xFF) == 0 || now < (packed >> 24)) return state;
        state.age = float(now - (packed >> 24)) / 1000.0f;
        if (state.age >= Wr64LensSeconds) return Wr64LensState();
        state.strength = float(packed & 0xFF) / 255.0f;
        state.seed = float((packed >> 8) & 0xFF);
        return state;
    }
}
