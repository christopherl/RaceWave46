#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "rt64_wr64_course_light.h"
#include "rt64_wr64_gloss.h"
#include "rt64_wr64_shafts.h"

namespace RT64 {
    // The volcanic crater takes the place of a course of the game and has a sky,
    // light and water of its own. Zero without it, else how angry the volcano is,
    // from one to three. The scenery writes it, the renderer reads it.
    inline std::atomic<float> wr64VolcanoFury{ 0.0f };
    inline float wr64Volcano() { return wr64VolcanoFury.load(std::memory_order_relaxed); }
    inline constexpr std::array<float, 3> Wr64VolcanoSummit{ 0.0f, 2450.0f, 300.0f };

    // Where lava runs into the water, steam rises. The scenery keeps the places,
    // at the height the water has, and how much of it there is.
    using Wr64Steam = std::array<float, 4>; // x, y, z, strength
    inline constexpr size_t Wr64SteamCount = 8; // Must match FramebufferParams.
    class Wr64Steams {
        mutable std::mutex mutex_;
        std::shared_ptr<const std::vector<Wr64Steam>> steams_;
    public:
        void set(std::vector<Wr64Steam> steams) {
            auto next = steams.empty() ? nullptr : std::make_shared<const std::vector<Wr64Steam>>(std::move(steams));
            const std::scoped_lock lock(mutex_);
            steams_ = std::move(next);
        }
        // Those nearest to a place; the farthest thin out, so that none appears at once.
        std::array<Wr64Steam, Wr64SteamCount> nearest(float x, float z) const {
            std::shared_ptr<const std::vector<Wr64Steam>> all;
            { const std::scoped_lock lock(mutex_); all = steams_; }
            std::array<Wr64Steam, Wr64SteamCount> result{};
            if (!all) return result;
            std::vector<std::pair<float, const Wr64Steam *>> order;
            for (const auto &steam : *all) if (steam[3] > 0.0f) order.push_back({ std::hypot(steam[0] - x, steam[2] - z), &steam });
            std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            const float reach = order.size() > Wr64SteamCount ? order[Wr64SteamCount].first : 1e9f;
            for (size_t i = 0; i < std::min(order.size(), Wr64SteamCount); ++i) {
                result[i] = *order[i].second;
                result[i][3] *= std::clamp((reach - order[i].first) / (reach * 0.2f), 0.0f, 1.0f);
            }
            return result;
        }
    };
    inline Wr64Steams wr64Steams;

    // A quake shakes the picture for a moment. It ends by the clock, also in a paused game.
    inline std::atomic<uint64_t> wr64QuakeBegan{ 0 }; // Milliseconds of wr64LensClock, times 256, and its strength.
    inline void wr64Quake(float strength, uint64_t now) {
        wr64QuakeBegan.store((now << 8U) | uint64_t(std::clamp(strength, 0.0f, 1.0f) * 255.0f), std::memory_order_relaxed);
    }
    inline float wr64QuakeTime(uint64_t now) {
        const uint64_t began = wr64QuakeBegan.load(std::memory_order_relaxed) >> 8U;
        return now >= began ? float(double(now - began) / 1000.0) : 1e6f;
    }
    inline float wr64QuakeShake(uint64_t now) {
        const float t = wr64QuakeTime(now), strength = float(wr64QuakeBegan.load(std::memory_order_relaxed) & 255U) / 255.0f;
        if (strength <= 0.0f || t >= 3.0f) return 0.0f;
        return strength * std::min(t / 0.15f, 1.0f) * std::exp(-t * 1.1f) * std::min((3.0f - t) / 0.6f, 1.0f);
    }

    // The sky between the smoke: near the horizon and high above.
    struct Wr64VolcanoSky { std::array<float, 3> low, high; };
    inline constexpr Wr64VolcanoSky wr64VolcanoSky(float fury) {
        const float t = fury < 1.0f ? 0.0f : fury > 3.0f ? 1.0f : (fury - 1.0f) * 0.5f;
        const auto mix = [t](float a, float b) { return a + (b - a) * t; };
        return { { mix(0.80f, 0.95f), mix(0.34f, 0.24f), mix(0.20f, 0.07f) }, { mix(0.34f, 0.30f), mix(0.11f, 0.045f), mix(0.10f, 0.035f) } };
    }

    // As the tables of the courses have it: dull red daylight, embers below.
    inline constexpr Wr64CourseSunlight Wr64VolcanoLight{ { 1.22f, 0.84f, 0.68f }, { 0.80f, 0.58f, 0.56f } };
    inline constexpr Wr64ShaftLook Wr64VolcanoShafts{ { 1.00f, 0.42f, 0.18f }, 0.45f, 4.5f };
    inline constexpr Wr64GlossScene Wr64VolcanoGloss{ { 0.30f, 0.11f, 0.10f }, { 0.85f, 0.34f, 0.16f }, { 0.08f, 0.05f, 0.05f }, 0.40f };
}
