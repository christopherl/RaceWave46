#pragma once

#include <algorithm>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Light shafts through gaps in the clouds and past the scenery, one is the usual amount.
    inline Wr64PerCourse<float> wr64ShaftSetting{ 0.0f };
    inline void setWr64Shafts(uint32_t course, double percent) { wr64ShaftSetting.set(course, float(std::clamp(percent, 0.0, 200.0) / 100.0)); }

    struct Wr64ShaftLook {
        float light[3];
        float strength;
        float count;   // How many gaps stand around the sun, roughly.
    };
    inline constexpr Wr64ShaftLook wr64ShaftLook(uint32_t course) {
        constexpr Wr64ShaftLook looks[Wr64CourseCount] = {
            { { 1.00f, 0.97f, 0.88f }, 0.60f, 4.0f }, // Dolphin Park
            { { 1.00f, 0.98f, 0.90f }, 0.55f, 4.0f }, // Sunny Beach
            { { 1.00f, 0.80f, 0.46f }, 1.00f, 4.5f }, // Sunset Bay: gold
            { { 0.72f, 0.80f, 0.86f }, 0.50f, 3.0f }, // Marine Fortress: rents in the storm
            { { 0.96f, 0.92f, 0.80f }, 0.40f, 4.5f }, // Drake Lake: stays calm
            { { 1.00f, 0.92f, 0.76f }, 0.85f, 4.5f }, // Port Blue: between the cranes
            { { 0.66f, 0.62f, 0.95f }, 0.45f, 4.0f }, // Twilight City: moonlight
            { { 1.00f, 0.97f, 0.86f }, 0.65f, 4.0f }, // Southern Island
            { { 0.94f, 0.97f, 1.00f }, 0.55f, 4.0f }, // Glacier Coast
        };
        return looks[course < Wr64CourseCount ? course : 0];
    }
}
