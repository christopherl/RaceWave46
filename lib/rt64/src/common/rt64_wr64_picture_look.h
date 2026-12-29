#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Glow of bright places and the colors of the whole picture, per course.
    // One is the usual strength. The interface writes both.
    inline Wr64PerCourse<float> wr64GlowSetting{ 0.0f }, wr64GradeSetting{ 0.0f };
    inline void setWr64Glow(uint32_t course, double percent) { wr64GlowSetting.set(course, float(std::clamp(percent, 0.0, 200.0) / 100.0)); }
    inline void setWr64Grade(uint32_t course, double percent) { wr64GradeSetting.set(course, float(std::clamp(percent, 0.0, 100.0) / 100.0)); }

    struct Wr64Grade {
        float dark[3], bright[3]; // Tints of dark and of bright places.
        float saturation, contrast;
    };

    // Each keeps the character the course already has and leans into it.
    inline constexpr Wr64Grade wr64CourseGrade(uint32_t course) {
        constexpr Wr64Grade grades[Wr64CourseCount] = {
            { { 0.96f, 1.00f, 1.05f }, { 1.03f, 1.01f, 0.97f }, 1.06f, 0.18f }, // Dolphin Park: clear morning
            { { 0.95f, 1.01f, 1.06f }, { 1.04f, 1.01f, 0.95f }, 1.08f, 0.20f }, // Sunny Beach: high sun
            { { 1.03f, 0.97f, 0.95f }, { 1.06f, 1.00f, 0.90f }, 1.04f, 0.20f }, // Sunset Bay: amber and gold
            { { 0.92f, 0.99f, 1.06f }, { 0.97f, 1.01f, 1.02f }, 0.80f, 0.24f }, // Marine Fortress: cold storm
            { { 0.95f, 1.00f, 1.06f }, { 1.03f, 1.01f, 0.96f }, 0.98f, 0.14f }, // Drake Lake: misty dawn
            { { 0.94f, 1.00f, 1.05f }, { 1.05f, 1.01f, 0.93f }, 0.96f, 0.24f }, // Port Blue: rust and steel
            { { 0.94f, 0.96f, 1.10f }, { 1.05f, 1.00f, 0.96f }, 1.10f, 0.20f }, // Twilight City: neon at night
            { { 0.96f, 1.02f, 1.03f }, { 1.05f, 1.01f, 0.94f }, 1.08f, 0.18f }, // Southern Island: warm tropics
            { { 0.93f, 1.00f, 1.08f }, { 1.00f, 1.01f, 1.02f }, 0.96f, 0.20f }, // Glacier Coast: thin cold air
        };
        return grades[course < Wr64CourseCount ? course : 0];
    }

    // The course on screen plus one in the low 8 bits, milliseconds above. The
    // workload producer writes it for pictures that show a course's sky.
    inline std::atomic<uint64_t> wr64LookSeen{ 0 };
    inline void wr64ShowLook(uint32_t course, uint64_t now) {
        wr64LookSeen.store((now << 8) | uint64_t(std::min(course, 254u) + 1), std::memory_order_relaxed);
    }

    // Fades the look in on a course and out for menus. Presenting thread only.
    class Wr64LookFade {
    public:
        static constexpr uint64_t Missing = 250, FadeMs = 500; // Milliseconds.
        uint32_t course = 0;
        float update(uint64_t now) {
            const uint64_t seen = wr64LookSeen.load(std::memory_order_relaxed);
            const bool here = seen != 0 && now < (seen >> 8) + Missing;
            if (here) course = uint32_t(seen & 0xFF) - 1;
            const float step = float(now > last_ ? std::min<uint64_t>(now - last_, FadeMs) : 0) / float(FadeMs);
            last_ = now;
            level_ += std::clamp((here ? 1.0f : 0.0f) - level_, -step, step);
            return level_;
        }
    private:
        uint64_t last_ = 0;
        float level_ = 0.0f;
    };
}
