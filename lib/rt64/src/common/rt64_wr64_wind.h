#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // Strength of the wind in the plants of a course, from 0 to 1.
    inline Wr64PerCourse<float> wr64WindSetting{ 0.0f };

    // How a vertex moves is kept in the flag word of its own data, which the
    // game leaves at zero: a mark, how far it bends with the wind and how much
    // it flutters, 63 at most each.
    inline constexpr uint16_t Wr64WindMark = 0xA000U;
    inline constexpr uint16_t wr64WindFlag(float bend, float flutter) {
        const auto six = [](float v) { return uint16_t(std::clamp(v, 0.0f, 1.0f) * 63.0f + 0.5f); };
        const uint16_t moves = uint16_t((six(bend) << 6U) | six(flutter));
        return moves != 0 ? uint16_t(Wr64WindMark | moves) : uint16_t(0);
    }
    // Only course scenery and models added to it carry the mark.
    inline constexpr bool wr64WindMoves(uint16_t flag, uint32_t segmentedAddress) {
        return (flag & 0xF000U) == Wr64WindMark && ((segmentedAddress >> 24) == 0x0DU || segmentedAddress >= 0x80800000U);
    }

    // The storm of Marine Fortress tears at its trees, Drake Lake lies still.
    inline float wr64WindForce(uint32_t course) {
        constexpr std::array<float, Wr64CourseCount> force = { 1.0f, 0.85f, 0.70f, 1.60f, 0.45f, 1.0f, 0.75f, 1.10f, 1.0f };
        return force[course < Wr64CourseCount ? course : 0];
    }

    // Offset of a vertex in world units. It depends on nothing but the place,
    // so parts of a plant that touch stay together. The wind blows the way the
    // clouds drift, and its gusts run over the land.
    inline std::array<float, 3> wr64WindOffset(uint16_t flag, float x, float y, float z, double seconds, float force) {
        constexpr float DirectionX = 0.851f, DirectionZ = 0.526f, Reach = 76.0f, Shiver = 13.0f;
        const float bend = float((flag >> 6U) & 63U) / 63.0f, flutter = float(flag & 63U) / 63.0f;
        const float along = x * DirectionX + z * DirectionZ, across = z * DirectionX - x * DirectionZ;
        const float t = float(std::fmod(seconds, 6283.1853071795865)); // Whole turns of every rate below.
        const float gust = 0.62f + 0.24f * std::sin(0.40f * t - along * 0.0009f) + 0.14f * std::sin(0.93f * t - along * 0.0016f + across * 0.0006f);
        const float sway = std::sin(1.50f * t - along * 0.0021f + across * 0.0011f);
        const float push = bend * Reach * force * gust * (0.45f + 0.50f * sway);
        const float side = bend * Reach * force * gust * 0.16f * std::sin(1.10f * t + across * 0.0024f);
        const float shiver = flutter * Shiver * force * (0.35f + 0.65f * gust);
        const float a = std::sin(5.30f * t + x * 0.031f + y * 0.019f), b = std::sin(6.70f * t + z * 0.029f - y * 0.023f), c = std::sin(4.60f * t + (x + z) * 0.024f);
        return { push * DirectionX - side * DirectionZ + shiver * 0.55f * a, shiver * c - std::fabs(push) * bend * 0.16f, push * DirectionZ + side * DirectionX + shiver * 0.55f * b };
    }

    // Time of the wind. One step for each picture the game makes, in whole
    // sixtieths of a second, so uneven delivery does not show in the motion.
    class Wr64WindClock {
        uint64_t picture_ = 0, last_ = 0;
        double now_ = 0.0, before_ = 0.0;
    public:
        void advance(uint64_t picture, uint64_t milliseconds) {
            if (picture == picture_) return;
            picture_ = picture;
            const uint64_t passed = last_ != 0 && milliseconds > last_ ? milliseconds - last_ : 0;
            last_ = milliseconds;
            before_ = now_;
            now_ += std::round(double(std::min<uint64_t>(passed, 100)) * 0.06) / 60.0;
        }
        double now() const { return now_; }
        double before() const { return before_; }
    };
}
