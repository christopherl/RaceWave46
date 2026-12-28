#pragma once

#include <array>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Tints of scenery in the sun and out of it. One is the painted color;
    // each pair averages close to it, so a course keeps its brightness.
    struct Wr64CourseSunlight { std::array<float, 3> sun{ 1, 1, 1 }, shade{ 1, 1, 1 }; };

    inline Wr64CourseSunlight wr64CourseSunlight(uint32_t course) {
        constexpr std::array<Wr64CourseSunlight, Wr64CourseCount> lights = {{
            { { 1.24f, 1.17f, 1.00f }, { 0.78f, 0.89f, 1.02f } }, // Dolphin Park: tropical noon
            { { 1.28f, 1.18f, 0.98f }, { 0.76f, 0.87f, 1.02f } }, // Sunny Beach: bright midday
            { { 1.45f, 1.02f, 0.66f }, { 0.68f, 0.56f, 0.86f } }, // Sunset Bay: gold and violet
            { { 1.00f, 1.05f, 1.10f }, { 0.66f, 0.74f, 0.86f } }, // Marine Fortress: storm light
            { { 1.14f, 1.12f, 1.00f }, { 0.74f, 0.85f, 0.92f } }, // Drake Lake: pale morning
            { { 1.22f, 1.08f, 0.88f }, { 0.72f, 0.81f, 0.97f } }, // Port Blue: hazy harbor sun
            { { 1.06f, 0.94f, 1.28f }, { 0.62f, 0.62f, 0.96f } }, // Twilight City: violet night
            { { 1.26f, 1.17f, 0.98f }, { 0.77f, 0.90f, 1.03f } }, // Southern Island: clear sun
            { { 1.16f, 1.12f, 1.05f }, { 0.72f, 0.87f, 1.12f } }, // Glacier Coast: blue snow shade
        }};
        return course < Wr64CourseCount ? lights[course] : Wr64CourseSunlight{};
    }
}
