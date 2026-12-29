#pragma once

#include <algorithm>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // How wet and shiny riders, craft and buoys are, one is the usual amount.
    inline Wr64PerCourse<float> wr64GlossSetting{ 0.0f };
    inline void setWr64Gloss(uint32_t course, double percent) {
        wr64GlossSetting.set(course, float(std::clamp(percent, 0.0, 200.0) / 100.0));
    }

    // What wet surfaces mirror: sky above, brighter or not at the horizon, sea
    // below; and the light, whose strength is zero where clouds hide it.
    struct Wr64GlossScene { float sky[3], horizon[3], sea[3], light; };
    inline constexpr Wr64GlossScene wr64GlossScene(uint32_t course) {
        constexpr Wr64GlossScene scenes[Wr64CourseCount] = {
            { { 0.36f, 0.60f, 0.92f }, { 0.86f, 0.93f, 1.00f }, { 0.05f, 0.30f, 0.38f }, 1.00f }, // Dolphin Park
            { { 0.32f, 0.58f, 0.95f }, { 0.88f, 0.95f, 1.00f }, { 0.08f, 0.38f, 0.45f }, 1.10f }, // Sunny Beach
            { { 0.55f, 0.36f, 0.48f }, { 1.00f, 0.66f, 0.30f }, { 0.42f, 0.22f, 0.12f }, 1.10f }, // Sunset Bay
            { { 0.30f, 0.34f, 0.40f }, { 0.44f, 0.50f, 0.56f }, { 0.05f, 0.10f, 0.13f }, 0.12f }, // Marine Fortress
            { { 0.60f, 0.68f, 0.74f }, { 0.85f, 0.88f, 0.88f }, { 0.12f, 0.20f, 0.20f }, 0.45f }, // Drake Lake
            { { 0.40f, 0.54f, 0.76f }, { 0.86f, 0.89f, 0.92f }, { 0.06f, 0.16f, 0.24f }, 0.90f }, // Port Blue
            { { 0.12f, 0.09f, 0.26f }, { 0.52f, 0.30f, 0.62f }, { 0.04f, 0.04f, 0.12f }, 0.55f }, // Twilight City
            { { 0.34f, 0.60f, 0.92f }, { 0.88f, 0.95f, 1.00f }, { 0.04f, 0.30f, 0.34f }, 1.05f }, // Southern Island
            { { 0.50f, 0.68f, 0.90f }, { 0.92f, 0.96f, 1.00f }, { 0.16f, 0.34f, 0.42f }, 0.80f }, // Glacier Coast
        };
        return scenes[course < Wr64CourseCount ? course : 0];
    }
}
