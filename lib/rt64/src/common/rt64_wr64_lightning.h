#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Lightning over a course, zero to one: how often it strikes.
    inline Wr64PerCourse<float> wr64LightningSetting{ 0.0f };
    inline void setWr64Lightning(uint32_t course, double percent) {
        wr64LightningSetting.set(course, float(std::clamp(percent, 0.0, 100.0) / 100.0));
    }
    inline float wr64Lightning(uint32_t course) { return course < Wr64CourseCount ? wr64LightningSetting.get(course) : 0.0f; }

    enum class Wr64FlashStyle : uint32_t { Off, Soft, Full };
    inline std::atomic<Wr64FlashStyle> wr64FlashStyle{ Wr64FlashStyle::Full };

    struct Wr64Strike {
        uint64_t start = 0; // Milliseconds of wr64LensClock; zero is none.
        uint32_t seed = 0;
        float distance = 0.0f; // Zero overhead, one at the horizon.

        float random(uint32_t which) const {
            uint32_t h = (seed + 1) * 0x9E3779B1u + which * 0x85EBCA77u;
            h ^= h >> 15; h *= 0xC2B2AE3Du; h ^= h >> 13; h *= 0x27D4EB2Fu; h ^= h >> 16;
            return float(h >> 8) / 16777216.0f;
        }
        // A bolt is seen, not only its light behind the clouds.
        bool bolt() const { return random(1) < 0.55f; }
        // Sound needs its time.
        float thunderDelay() const { return 0.25f + 6.0f * distance; }

        // How bright the scene is lit, zero to one: up to three strokes through
        // the same channel and an afterglow, or one slow swell without flicker.
        float light(uint64_t now, Wr64FlashStyle style) const {
            if (start == 0 || now < start || style == Wr64FlashStyle::Off) return 0.0f;
            const float t = float(now - start) / 1000.0f, power = 1.0f - 0.6f * distance;
            if (t > 2.0f) return 0.0f;
            if (style == Wr64FlashStyle::Soft) return 0.35f * power * std::sin(1.5707963f * std::min(t / 0.25f, 1.0f)) * std::exp(-std::max(t - 0.25f, 0.0f) / 0.35f);
            float level = 0.22f * std::exp(-t / 0.32f), at = 0.0f;
            const int strokes = 1 + int(random(2) * 3.0f);
            for (int i = 0; i < strokes; ++i) {
                if (t >= at) level += (i == 0 ? 0.78f : 0.35f + 0.4f * random(10 + i)) * std::exp(-(t - at) / 0.07f);
                at += 0.11f + 0.12f * random(20 + i);
            }
            return power * std::min(level, 1.0f);
        }
    };

    // Time in the upper 40 bits, then the seed, then the distance.
    inline std::atomic<uint64_t> wr64StrikeNow{ 0 };
    inline void wr64PublishStrike(const Wr64Strike &strike) {
        wr64StrikeNow.store((strike.start << 24) | (uint64_t(strike.seed & 0xFFFF) << 8) |
            uint64_t(std::clamp(strike.distance, 0.0f, 1.0f) * 255.0f), std::memory_order_release);
    }
    inline Wr64Strike wr64CurrentStrike() {
        const uint64_t packed = wr64StrikeNow.load(std::memory_order_acquire);
        return { packed >> 24, uint32_t(packed >> 8) & 0xFFFF, float(packed & 0xFF) / 255.0f };
    }

    // Decides when it strikes. Called for every picture of a course's sky.
    class Wr64Thunderstorm {
    public:
        // True when a strike begins with this picture.
        bool update(uint64_t now, float strength) {
            const bool returned = now > last_ + 1000 || now < last_;
            last_ = now;
            if (returned) { due_ = now + uint64_t(2500.0f + 3000.0f * next()); return false; }
            if (now < due_) return false;
            Wr64Strike strike;
            strike.start = now;
            strike.seed = ++count_;
            strike.distance = next();
            // Rarely two at once; mostly the sky takes a rest.
            const float rest = next() < 0.18f ? 1.2f : 6.0f + 14.0f * next();
            due_ = now + uint64_t(1000.0f * rest / std::clamp(strength, 0.1f, 1.0f));
            wr64PublishStrike(strike);
            return true;
        }
    private:
        uint64_t last_ = 0, due_ = 0;
        uint32_t count_ = 0, state_ = 0x6D2B79F5u;
        float next() {
            state_ ^= state_ << 13; state_ ^= state_ >> 17; state_ ^= state_ << 5;
            return float(state_ >> 8) / 16777216.0f;
        }
    };
}
