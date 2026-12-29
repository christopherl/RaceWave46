#pragma once

#include <algorithm>
#include <array>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // How wet the land is where the water meets it, one is the usual amount.
    inline Wr64PerCourse<float> wr64ShorelineSetting{ 0.0f };
    inline void setWr64Shoreline(uint32_t course, double percent) {
        wr64ShorelineSetting.set(course, float(std::clamp(percent, 0.0, 200.0) / 100.0));
    }

    // How far up the water runs, how dark it leaves the ground, and its foam.
    // Water ends softly on beaches; along walls that would cost time unseen.
    struct Wr64Shoreline { float reach, dark, foam; bool soft; };
    inline Wr64Shoreline wr64Shoreline(uint32_t course) {
        constexpr std::array<Wr64Shoreline, Wr64CourseCount> shores = {{
            { 9.0f, 0.42f, 1.00f, true }, // Dolphin Park
            { 7.0f, 0.38f, 0.90f, true }, // Sunny Beach
            { 7.0f, 0.42f, 0.80f, true }, // Sunset Bay
            { 12.0f, 0.45f, 0.90f, false }, // Marine Fortress: high waves on dark stone
            { 3.5f, 0.35f, 0.15f, true }, // Drake Lake: still water
            { 6.0f, 0.42f, 0.45f, false }, // Port Blue: harbor walls
            { 6.0f, 0.40f, 0.35f, false }, // Twilight City
            { 8.0f, 0.42f, 0.90f, true }, // Southern Island
            { 6.0f, 0.20f, 0.45f, true }, // Glacier Coast: snow soaks, but stays pale
        }};
        return course < Wr64CourseCount ? shores[course] : Wr64Shoreline{};
    }
}
