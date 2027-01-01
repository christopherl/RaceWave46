#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace RT64 {
    // Bats below the roofs of the crater's caves. They hang there until somebody
    // comes near, then follow the cave into the open and away over the rocks.
    // All corners of a bat lie where it hangs; which corner of which bat one is
    // stands in the flag word of its data, beside the mark of the wind.
    inline constexpr uint32_t Wr64BatLimit = 64, Wr64BatCorners = 24;
    inline constexpr uint16_t Wr64BatMark = 0xB000U;
    inline constexpr uint16_t wr64BatFlag(uint32_t bat, uint32_t corner) { return uint16_t(Wr64BatMark | (bat << 5U) | corner); }
    inline constexpr bool wr64BatMoves(uint16_t flag, uint32_t address) {
        return (flag & 0xF000U) == Wr64BatMark && (flag & 31U) < Wr64BatCorners && address >= 0x80800000U;
    }

    struct Wr64Flight {                        // The middle of the way through a cave and beyond.
        std::vector<std::array<float, 2>> way; // x and z.
        std::vector<float> run;                // How far each lies along it.
        float open = 0.0f;                     // Where the roof ends.
    };
    struct Wr64Bat { uint32_t flight = 0; float along = 0.0f, aside = 0.0f; };
    struct Wr64Colony { std::vector<Wr64Flight> flights; std::vector<Wr64Bat> bats; };

    class Wr64Bats {
        mutable std::mutex mutex_;
        std::shared_ptr<const Wr64Colony> colony_;
        std::atomic<double> clock_{ 0.0 };
        std::array<std::atomic<double>, Wr64BatLimit> since_{}; // When it took off, or one of the two below.
    public:
        static constexpr double Hangs = -1.0, Startled = -2.0;
        static constexpr float Away = 9.0f; // Seconds until one is out of sight.
        void set(std::shared_ptr<const Wr64Colony> colony) {
            for (auto &since : since_) since.store(Hangs, std::memory_order_relaxed);
            const std::scoped_lock lock(mutex_);
            colony_ = std::move(colony);
        }
        std::shared_ptr<const Wr64Colony> get() const { const std::scoped_lock lock(mutex_); return colony_; }
        // The game tells how far away the nearest craft is.
        void approach(uint32_t bat, float distance) {
            double since = since_[bat].load(std::memory_order_relaxed);
            if (since == Hangs && distance < 1450.0f) since_[bat].compare_exchange_strong(since, Startled, std::memory_order_relaxed);
            else if (since >= 0.0 && distance > 3500.0f && clock_.load(std::memory_order_relaxed) > since + Away)
                since_[bat].compare_exchange_strong(since, Hangs, std::memory_order_relaxed);
        }
        void tick(double now) {
            clock_.store(now, std::memory_order_relaxed);
            for (uint32_t i = 0; i < Wr64BatLimit; ++i) {
                double startled = Startled; // Not all at once.
                since_[i].compare_exchange_strong(startled, now + 0.06 * double((i * 7U) % 11U), std::memory_order_relaxed);
            }
        }
        // Seconds in the air; less than zero while it hangs.
        float flown(uint32_t bat, double now) const {
            const double since = since_[bat].load(std::memory_order_relaxed);
            return since < 0.0 ? -1.0f : float(now - since);
        }
    };
    inline Wr64Bats wr64Bats;

    // Where its middle is. Low roofs first, then up and apart.
    inline std::array<float, 3> wr64BatPlace(const Wr64Flight &flight, const Wr64Bat &bat, uint32_t number, const std::array<float, 3> &roost, float t) {
        if (t <= 0.0f || flight.way.size() < 2) return roost;
        const float own = float((number * 37U) % 64U) / 63.0f, other = float((number * 23U + 11U) % 64U) / 63.0f;
        const float speed = 860.0f + 220.0f * own, start = 0.45f;
        const float flown = t < start ? speed * t * t / (2.0f * start) : speed * (t - start * 0.5f), run = bat.along + flown;
        size_t i = 0;
        while (i + 2 < flight.way.size() && flight.run[i + 1] < run) ++i;
        const auto &a = flight.way[i], &b = flight.way[i + 1];
        const float length = std::max(flight.run[i + 1] - flight.run[i], 1.0f), s = (run - flight.run[i]) / length; // Straight on past the end.
        // The way turns evenly, or a bat far aside would leap at each bend.
        const auto turn = [&](size_t at) {
            const auto &from = flight.way[at > 0 ? at - 1 : 0], &to = flight.way[std::min(at + 1, flight.way.size() - 1)];
            const float reach = std::max(std::hypot(to[0] - from[0], to[1] - from[1]), 1.0f);
            return std::array<float, 2>{ (to[0] - from[0]) / reach, (to[1] - from[1]) / reach };
        };
        const auto t0 = turn(i), t1 = turn(i + 1);
        const float share = std::clamp(s, 0.0f, 1.0f), x = t0[0] + (t1[0] - t0[0]) * share, z = t0[1] + (t1[1] - t0[1]) * share;
        const float leave = std::min(t / 0.9f, 1.0f), smooth = leave * leave * (3.0f - 2.0f * leave);
        const float out = std::max(run - flight.open, 0.0f);
        const float swerve = 46.0f * std::sin(t * (2.6f + 1.7f * other) + 6.0f * own) * smooth;
        const float aside = bat.aside + (150.0f * (own * 2.0f - 1.0f) - bat.aside) * smooth + swerve + (other - 0.5f) * out * 0.55f;
        const float height = roost[1] + (185.0f + 95.0f * other - roost[1]) * smooth + 22.0f * std::sin(t * (4.1f + 1.5f * own) + 5.0f * other) * smooth + out * (0.22f + 0.22f * own) + out * out * 0.00006f;
        return { a[0] + (b[0] - a[0]) * s + z * aside, height, a[1] + (b[1] - a[1]) * s - x * aside };
    }

    // One corner in the world: two wings of an inner and an outer half, a body
    // and its ears. Side, up and forward, in widths of a wing.
    inline std::array<float, 3> wr64BatCorner(const Wr64Colony &colony, uint16_t flag, const std::array<float, 3> &roost, float t) {
        const uint32_t number = (flag >> 5U) & 63U, corner = flag & 31U;
        if (number >= colony.bats.size() || colony.bats[number].flight >= colony.flights.size()) return roost;
        constexpr float Shape[Wr64BatCorners][3] = {
            { 0.05f, 0, 0.16f }, { 0.52f, 0, 0.34f }, { 0.50f, 0, -0.20f }, { 0.05f, 0, -0.26f },
            { 0.52f, 0, 0.34f }, { 1.06f, 0, 0.02f }, { 0.80f, 0, -0.10f }, { 0.50f, 0, -0.20f },
            { -0.05f, 0, 0.16f }, { -0.52f, 0, 0.34f }, { -0.50f, 0, -0.20f }, { -0.05f, 0, -0.26f },
            { -0.52f, 0, 0.34f }, { -1.06f, 0, 0.02f }, { -0.80f, 0, -0.10f }, { -0.50f, 0, -0.20f },
            { 0.10f, 0.03f, 0.10f }, { 0, -0.09f, 0.34f }, { -0.10f, 0.03f, 0.10f }, { 0, 0.05f, -0.40f },
            { 0.09f, 0.17f, 0.27f }, { 0, 0.03f, 0.36f }, { -0.09f, 0.17f, 0.27f }, { 0, 0.04f, 0.12f },
        };
        const Wr64Bat &bat = colony.bats[number];
        const Wr64Flight &flight = colony.flights[bat.flight];
        const float own = float((number * 37U) % 64U) / 63.0f;
        const float gone = std::clamp((Wr64Bats::Away - t) / 1.5f, 0.0f, 1.0f), size = (52.0f + 14.0f * own) * (t > 0.0f ? gone : 1.0f);
        const auto unit = [](std::array<float, 3> v) { const float l = std::max(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 1e-4f); return std::array<float, 3>{ v[0] / l, v[1] / l, v[2] / l }; };
        const auto at = wr64BatPlace(flight, bat, number, roost, t), soon = wr64BatPlace(flight, bat, number, roost, std::max(t, 0.0f) + 0.05f);
        const auto course = unit({ soon[0] - at[0], (soon[1] - at[1]) * 0.6f, soon[2] - at[2] });
        // Head down at first, wings around the body; then it drops, turns and opens them.
        const float open = std::clamp(t / 0.40f, 0.0f, 1.0f), turn = open * open * (3.0f - 2.0f * open);
        const float level = std::max(std::hypot(course[0], course[2]), 1e-3f);
        const std::array<float, 3> side = { course[2] / level, 0.0f, -course[0] / level };
        const auto front = unit({ course[0] * turn, course[1] * turn - (1.0f - turn), course[2] * turn });
        const std::array<float, 3> up = { front[1] * side[2] - front[2] * side[1], front[2] * side[0] - front[0] * side[2], front[0] * side[1] - front[1] * side[0] };
        const float upward = up[1] < -0.01f ? -1.0f : 1.0f;
        const float *shape = Shape[corner];
        float across = shape[0], high = shape[1], along = shape[2];
        if (corner < 16) {
            const float beat = std::sin(t * (31.0f + 9.0f * own) + 6.0f * own), out = std::fabs(across);
            const float angle = turn * (0.18f + 0.80f * beat) * (out > 0.4f ? 1.0f : 0.0f), bent = out > 0.6f ? angle * 1.25f - turn * 0.25f : angle;
            const float inner = std::min(out, 0.51f), outer = out - inner;
            high = std::sin(angle) * inner + std::sin(bent) * outer;
            const float spread = 0.17f + 0.83f * turn;
            across = std::copysign((std::cos(angle) * inner + std::cos(bent) * outer) * spread, across);
            high += (1.0f - turn) * out * 0.10f;
        } else if (t <= 0.0f) along *= 1.15f;
        const float hang = (1.0f - turn) * 0.42f; // By its feet, not its middle.
        std::array<float, 3> place{};
        for (size_t k = 0; k < 3; ++k) place[k] = at[k] + size * (side[k] * across + up[k] * upward * high + front[k] * (along + hang));
        return place;
    }
}
