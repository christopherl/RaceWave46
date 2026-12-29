#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Rain over a course, zero to one. The interface writes it.
    inline Wr64PerCourse<float> wr64RainSetting{ 0.0f };
    inline void setWr64Rain(uint32_t course, double percent) {
        wr64RainSetting.set(course, float(std::clamp(percent, 0.0, 100.0) / 100.0));
    }
    inline float wr64Rain(uint32_t course) { return course < Wr64CourseCount ? wr64RainSetting.get(course) : 0.0f; }

    // Strength in the low 8 bits, the time in milliseconds above them. The
    // workload producer writes it for every picture that shows a course's sky,
    // so menus stay dry while a paused race does not.
    inline std::atomic<uint64_t> wr64RainSeen{ 0 };
    inline void wr64ShowRain(float strength, uint64_t now) {
        wr64RainSeen.store((now << 8) | uint64_t(std::clamp(strength, 0.0f, 1.0f) * 255.0f), std::memory_order_relaxed);
    }

    // The storm's wind: it veers from one side to the other and comes in gusts.
    struct Wr64RainWind {
        float angle = 0.0f; // Of the falling rain from straight down, in radians.
        float gust = 0.0f;  // Zero in a lull, one at the height of a gust.
        float run = 0.0f;   // Picture heights fallen. Adds up, so that a change of speed never jumps.

        void advance(float seconds) {
            time_ = std::fmod(time_ + double(seconds), 3600.0);
            const float t = float(time_);
            const float wave = 0.5f + 0.32f * std::sin(t * 0.83f) + 0.18f * std::sin(t * 1.97f + 2.0f);
            gust = wave * wave * (3.0f - 2.0f * wave);
            // A gust lays the rain over; in a lull it falls more steeply.
            const float side = std::sin(t * 0.29f + 0.9f) + 0.45f * std::sin(t * 0.71f + 4.0f);
            angle = std::clamp(side * (0.40f + 0.55f * gust) + 0.09f * std::sin(t * 2.7f), -1.25f, 1.25f);
            run = std::fmod(run + seconds * (1.9f + 1.5f * gust), 4096.0f);
        }
    private:
        double time_ = 0.0;
    };

    // Fades the rain in and out. Presenting thread only.
    class Wr64RainFade {
    public:
        static constexpr uint64_t Missing = 250, FadeMs = 600; // Milliseconds.
        float update(uint64_t now) {
            const uint64_t seen = wr64RainSeen.load(std::memory_order_relaxed);
            const bool here = seen != 0 && now < (seen >> 8) + Missing;
            const float target = here ? float(seen & 0xFF) / 255.0f : 0.0f;
            const float step = float(now > last_ ? std::min<uint64_t>(now - last_, FadeMs) : 0) / float(FadeMs);
            if (last_ != 0 && now > last_) wind_.advance(float(std::min<uint64_t>(now - last_, 100)) / 1000.0f);
            last_ = now;
            level_ += std::clamp(target - level_, -step, step);
            return level_;
        }
        const Wr64RainWind &wind() const { return wind_; }
    private:
        uint64_t last_ = 0;
        float level_ = 0.0f;
        Wr64RainWind wind_;
    };
}
