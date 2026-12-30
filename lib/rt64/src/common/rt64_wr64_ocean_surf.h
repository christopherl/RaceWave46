#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <utility>
#include <vector>

#include "rt64_wr64_ocean_foam.h"
#include "rt64_wr64_ocean_swell.h"

namespace RT64 {
    // The open swell plus what a coast and the wind make of it: breakers that
    // rise, topple and run out on the beach, now and then a group of high
    // waves, and whitecaps drifting downwind.
    class Wr64Ocean {
    public:
        static constexpr int Cells = Wr64OceanSwell::Cells;
        static constexpr float Gravity = 390.0f, Slope = 0.1f; // The beach drops 1 in 10.
        static constexpr float SurfReach = 1300.0f, SurfPeriod = 5.2f, SurfHeight = 46.0f;

        struct Weather {
            Wr64OceanSwell::Sea sea;
            bool surf = true;           // Breakers on the beaches.
            float surfHeight = SurfHeight;
            float capLimit = 2.75f;     // How much sharper than usual a crest is when it topples.
            float capLife = 3.2f;       // Seconds.
            float drift = 26.0f;        // Of the foam with the wind, units per second.
            float groupHeight = 26.0f, groupSpread = 16.0f;
            float pause = 8.0f, pauseSpread = 16.0f; // Seconds between groups.
            float coastShare = 0.12f, coastReach = 950.0f; // Swell left at the shore.
            float storm = 0.0f;         // Dark water and torn foam for the renderer.
        };
        // Steep, high and white, for a course with walls instead of beaches.
        static Weather stormy() {
            Weather w;
            w.sea.longest = 2100.0; w.sea.shortest = 230.0; w.sea.height = 18.0;
            w.surf = false;
            w.capLimit = 1.75f; w.capLife = 4.8f; w.drift = 46.0f;
            w.groupHeight = 32.0f; w.groupSpread = 16.0f;
            w.pause = 3.0f; w.pauseSpread = 8.0f;
            w.coastShare = 0.45f; w.coastReach = 500.0f;
            w.storm = 1.0f;
            return w;
        }
        // The sea of each course, by the game's own numbers.
        static Weather of(uint32_t course) {
            Weather w;
            switch (course) {
            case 1: // Sunny Beach: a light breeze, low breakers.
                w.sea.longest = 1700.0; w.sea.height = 8.0; w.surfHeight = 30.0f;
                w.groupHeight = 15.0f; w.groupSpread = 9.0f; w.pause = 12.0f; w.pauseSpread = 18.0f;
                break;
            case 2: // Sunset Bay: long evening swell from far out.
                w.sea.longest = 2300.0; w.sea.shortest = 300.0; w.sea.height = 11.5; w.sea.choppiness = 0.8; w.surfHeight = 38.0f;
                w.groupHeight = 27.0f; w.groupSpread = 14.0f; w.capLimit = 3.0f;
                break;
            case 3: return stormy();
            case 4: // Drake Lake: ripples on a still lake, nothing that breaks.
                w.sea.longest = 800.0; w.sea.shortest = 210.0; w.sea.height = 1.8; w.sea.choppiness = 0.3; w.surf = false;
                w.capLimit = 99.0f; w.groupHeight = 0.0f; w.groupSpread = 0.0f; w.coastShare = 0.4f; w.coastReach = 300.0f;
                break;
            case 5: // Port Blue: short chop between the walls of the harbor.
                w.sea.longest = 1000.0; w.sea.shortest = 210.0; w.sea.height = 6.5; w.surf = false;
                w.capLimit = 3.2f; w.groupHeight = 10.0f; w.groupSpread = 8.0f; w.coastShare = 0.4f; w.coastReach = 450.0f;
                break;
            case 6: // Twilight City: night wind over the canals.
                w.sea.longest = 1200.0; w.sea.shortest = 220.0; w.sea.height = 5.5; w.surf = false;
                w.capLimit = 3.1f; w.groupHeight = 11.0f; w.groupSpread = 8.0f; w.coastShare = 0.25f; w.coastReach = 400.0f;
                break;
            case 7: // Southern Island: the open ocean rolls onto the reef.
                w.sea.longest = 2200.0; w.sea.height = 14.0;
                w.groupHeight = 30.0f; w.groupSpread = 15.0f; w.pause = 6.0f; w.pauseSpread = 12.0f; w.capLimit = 2.5f;
                break;
            case 8: // Glacier Coast: slow, heavy, round swell between the floes.
                w.sea.longest = 2300.0; w.sea.shortest = 340.0; w.sea.height = 9.0; w.sea.choppiness = 0.55; w.surf = false;
                w.capLimit = 3.3f; w.groupHeight = 20.0f; w.groupSpread = 12.0f; w.coastShare = 0.3f; w.coastReach = 600.0f;
                break;
            }
            return w;
        }

    private:
        using Point = std::array<float, 2>;
        Weather weather_;
        Wr64OceanSwell::Sea sea_;
        Wr64OceanSwell swell_;
        std::array<float, 2> wind_{};
        std::vector<std::array<int32_t, 6>> beside_;
        std::vector<float> height_, foam_, next_;
        double seconds_ = 0.0;
        float bendLimit_ = 0.0f;

        struct SurfCell { int32_t cell; float distance, travel, offset, along, exposure; Point toShore; };
        std::vector<SurfCell> surf_;
        std::vector<float> open_;      // Share of the open swell left at a cell.
        std::vector<Point> drift_;     // Foam movement, units per second.

        struct Group { bool active = false; double start = 0.0; float x = 0, z = 0, dx = 0, dz = 0, height = 0, wave = 0, life = 0; };
        Group group_;
        double nextGroup_ = 7.0;
        std::mt19937 random_{ 64 };

        float uniform() { return (float(random_() >> 8) + 0.5f) / 16777216.0f; }
        static float smooth(float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
        static float scatter(int32_t n) {
            uint32_t h = uint32_t(n) * 0x9E3779B1U; h ^= h >> 15; h *= 0x85EBCA77U; h ^= h >> 13;
            return float(h & 0xFFFF) / 65535.0f;
        }
        float sample(const std::vector<float> &from, int32_t own, float x, float z) const {
            const float down = z / 55.42562584f, across = x / 64.0f + down * 0.5f;
            const float c0 = std::floor(across), r0 = std::floor(down), u = across - c0, v = down - r0;
            const int row = own / Wr64OceanSwell::Columns + int(r0), column = own % Wr64OceanSwell::Columns + int(c0);
            const float low = from[Wr64OceanSwell::cell(column, row)], high = from[Wr64OceanSwell::cell(column + 1, row + 1)];
            return u > v ? low * (1.0f - u) + from[Wr64OceanSwell::cell(column + 1, row)] * (u - v) + high * v
                : low * (1.0f - v) + from[Wr64OceanSwell::cell(column, row + 1)] * (v - u) + high * u;
        }

        void addSurf() {
            for (const SurfCell &s : surf_) {
                const float depth = std::max(s.distance, 0.0f) * Slope;
                // Waves further out arrive later.
                const float phase = float(seconds_ / SurfPeriod) + s.travel / SurfPeriod + s.offset;
                const float number = std::floor(phase), f = phase - number;
                const int32_t id = int32_t(number);
                // No two waves are alike, along the beach or one after another.
                const float set = 0.72f + 0.28f * std::sin(number * 0.9f), own = scatter(id);
                const float patch = 0.82f + 0.18f * std::sin(s.along * (1.6f + own) + own * 40.0f);
                const float wanted = weather_.surfHeight * (0.45f + 0.55f * own) * set * patch * s.exposure * smooth(SurfReach, 420.0f, s.distance);
                // Higher than the water is deep: the wave has broken.
                const float limit = depth * 0.62f + 3.0f;
                const float broken = smooth(0.65f, 1.0f, wanted / limit);
                const float crest = std::min(wanted, limit) * smooth(-170.0f, 30.0f, s.distance);
                const float length = std::sqrt(Gravity * (depth + 4.0f)) * SurfPeriod;
                // The front steepens as the foot of the wave drags.
                const float steep = smooth(900.0f, 250.0f, s.distance);
                const float front = std::max(0.17f - 0.07f * steep, 62.0f / length), back = 0.17f + 0.07f * steep;
                const float side = (f - 0.5f) / (f < 0.5f ? front : back);
                const float shape = std::exp(-side * side);
                height_[s.cell] += crest * (shape - 0.22f);
                const float roller = f < 0.5f ? shape : std::exp(-side * side * 3.0f);
                if (broken > 0.0f && s.distance > -120.0f)
                    foam_[s.cell] = std::max(foam_[s.cell], broken * smooth(0.45f, 0.85f, roller) * std::min(1.0f, 0.35f + crest / 12.0f));
            }
        }

        void addGroup(float x, float z) {
            if (!group_.active && seconds_ >= nextGroup_ && std::isfinite(x) && std::isfinite(z)) {
                // Aim ahead of time, so the group is highest near the player.
                const float turn = std::atan2(wind_[1], wind_[0]) + (uniform() - 0.5f) * 0.7f;
                group_.dx = std::cos(turn); group_.dz = std::sin(turn);
                group_.wave = 1050.0f + 450.0f * uniform();
                group_.height = weather_.groupHeight + weather_.groupSpread * uniform();
                group_.life = 15.0f;
                const float travel = speed(group_) * 0.5f * group_.life * 0.5f, across = (uniform() - 0.5f) * 1300.0f;
                group_.x = x - group_.dx * travel - group_.dz * across;
                group_.z = z - group_.dz * travel + group_.dx * across;
                group_.start = seconds_; group_.active = true;
            }
            if (!group_.active) return;
            const float age = float(seconds_ - group_.start);
            if (age >= group_.life) {
                group_.active = false;
                nextGroup_ = seconds_ + weather_.pause + weather_.pauseSpread * uniform();
                return;
            }
            constexpr float turn = 6.2831853f, along = 560.0f, wide = 950.0f;
            const float k = turn / group_.wave, c = speed(group_), grown = std::sin(age / group_.life * 3.14159265f);
            // Deep water: a group moves at half the speed of its waves.
            const float gx = group_.x + group_.dx * c * 0.5f * age, gz = group_.z + group_.dz * c * 0.5f * age;
            const int row0 = int(std::lround(gz / 55.42562584f)), reach = int(wide * 2.4f / 55.0f);
            for (int r = row0 - reach; r <= row0 + reach; ++r) {
                const int column0 = int(std::lround(gx / 64.0f + float(r) * 0.5f)), span = int(wide * 2.4f / 64.0f);
                for (int q = column0 - span; q <= column0 + span; ++q) {
                    const auto p = Wr64OceanSwell::position(q, r);
                    const float dx = p[0] - gx, dz = p[1] - gz;
                    const float a = dx * group_.dx + dz * group_.dz, b = dz * group_.dx - dx * group_.dz;
                    const float fall = a * a / (along * along) + b * b / (wide * wide);
                    if (fall > 5.5f) continue;
                    const float phase = k * (a - c * 0.5f * age);
                    const size_t cell = Wr64OceanSwell::cell(q, r);
                    height_[cell] += group_.height * grown * grown * std::exp(-fall) * open_[cell] * (std::cos(phase) + 0.18f * std::cos(2.0f * phase));
                }
            }
        }
        static float speed(const Group &g) { return std::sqrt(Gravity * g.wave / 6.2831853f); }

        void moveFoam(float seconds) {
            const float keep = std::exp(-seconds / weather_.capLife);
            for (int32_t cell = 0; cell < Cells; ++cell)
                next_[cell] = std::max(sample(foam_, cell, -drift_[cell][0] * seconds, -drift_[cell][1] * seconds) * keep - 0.012f * seconds, 0.0f);
            foam_.swap(next_);
        }

        void breakCrests(float seconds) {
            double square = 0.0;
            for (int32_t cell = 0; cell < Cells; ++cell) {
                float bend = 6.0f * height_[cell];
                for (int32_t other : beside_[cell]) bend -= height_[other];
                next_[cell] = bend;
                square += double(bend) * bend;
            }
            // Only the sharpest few in a hundred crests topple.
            const float spread = float(std::sqrt(square / Cells));
            bendLimit_ = bendLimit_ > 0.0f ? bendLimit_ + (spread * weather_.capLimit - bendLimit_) * 0.02f : spread * weather_.capLimit;
            if (!(bendLimit_ > 1e-3f)) return;
            for (int32_t cell = 0; cell < Cells; ++cell) {
                const float high = height_[cell] / float(sea_.height);
                const float over = next_[cell] / bendLimit_ - 1.0f + std::clamp(high - 2.6f, 0.0f, 1.0f) * 0.35f;
                if (over > 0.0f && high > 0.4f) foam_[cell] = std::min(1.0f, foam_[cell] + std::min(over * 1.6f, 1.0f) * open_[cell] * seconds * 4.0f);
            }
        }

    public:
        Wr64Ocean() : Wr64Ocean(Weather()) {}
        explicit Wr64Ocean(const Weather &weather) : weather_(weather), sea_(weather.sea), swell_(weather.sea) {
            wind_ = { float(std::cos(sea_.wind)), float(std::sin(sea_.wind)) };
            beside_.resize(Cells); height_.resize(Cells); foam_.resize(Cells); next_.resize(Cells);
            for (int32_t cell = 0; cell < Cells; ++cell) {
                const int row = cell / Wr64OceanSwell::Columns, column = cell % Wr64OceanSwell::Columns;
                static constexpr int step[6][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}};
                for (int i = 0; i < 6; ++i) beside_[cell][i] = int32_t(Wr64OceanSwell::cell(column + step[i][0], row + step[i][1]));
            }
            restart();
        }

        // A new course without a known coast: open water everywhere.
        void restart() {
            std::fill(foam_.begin(), foam_.end(), 0.0f);
            open_.assign(Cells, 1.0f);
            drift_.assign(Cells, { wind_[0] * weather_.drift, wind_[1] * weather_.drift });
            surf_.clear();
            seconds_ = 0.0; group_ = {}; nextGroup_ = 7.0; random_.seed(64);
        }

        // ground(x, z): height of the course there, minus infinity if unknown
        // (deep). The grid wraps, so each cell takes the place nearest the
        // middle of the course.
        template <typename Ground> void coast(Ground &&ground, float level, float middleX, float middleZ) {
            constexpr float periods[3][2] = {{12288.0f, -7094.48f}, {0.0f, 14188.96f}, {12288.0f, 7094.48f}};
            std::vector<Point> place(Cells), shore;
            std::vector<float> above(Cells);
            for (int32_t cell = 0; cell < Cells; ++cell) {
                auto p = Wr64OceanSwell::position(cell % Wr64OceanSwell::Columns, cell / Wr64OceanSwell::Columns);
                for (int guard = 0; guard < 8; ++guard) {
                    Point best = p;
                    const auto away = [&](const Point &q) { return std::hypot(q[0] - middleX, q[1] - middleZ); };
                    for (const auto &t : periods) for (float sign : { -1.0f, 1.0f }) {
                        const Point q = { p[0] + sign * t[0], p[1] + sign * t[1] };
                        if (away(q) < away(best) - 0.5f) best = q;
                    }
                    if (best == p) break;
                    p = best;
                }
                place[cell] = p;
                above[cell] = ground(p[0], p[1]) - level;
            }
            for (int32_t cell = 0; cell < Cells; ++cell) for (int i = 0; i < 6; i += 2) {
                const int32_t other = beside_[cell][i];
                const float a = above[cell], b = above[other];
                if (!std::isfinite(a) || !std::isfinite(b) || (a < 0.0f) == (b < 0.0f)) continue;
                const float t = a / (a - b);
                const float dx = place[other][0] - place[cell][0], dz = place[other][1] - place[cell][1];
                if (dx * dx + dz * dz < 10000.0f) shore.push_back({ place[cell][0] + dx * t, place[cell][1] + dz * t });
            }
            surf_.clear();
            open_.assign(Cells, 1.0f);
            drift_.assign(Cells, { wind_[0] * weather_.drift, wind_[1] * weather_.drift });
            if (shore.empty()) return;
            for (int32_t cell = 0; cell < Cells; ++cell) {
                const Point p = place[cell];
                float nearest = 1.0e12f;
                Point to{};
                for (const Point &s : shore) {
                    const float dx = s[0] - p[0], dz = s[1] - p[1], square = dx * dx + dz * dz;
                    if (square < nearest) { nearest = square; to = { dx, dz }; }
                }
                const bool land = std::isfinite(above[cell]) && above[cell] >= 0.0f;
                const float distance = std::sqrt(nearest) * (land ? -1.0f : 1.0f);
                if (distance > SurfReach) continue;
                const float share = weather_.coastShare;
                open_[cell] = land ? share * smooth(-250.0f, 0.0f, distance) : share + (1.0f - share) * smooth(0.0f, weather_.coastReach, distance);
                if (distance < -250.0f) { drift_[cell] = {}; continue; }
                if (!weather_.surf) continue;
                SurfCell s;
                s.cell = cell; s.distance = distance;
                const float scale = 1.0f / std::max(std::fabs(distance), 1.0f) * (land ? -1.0f : 1.0f);
                s.toShore = { to[0] * scale, to[1] * scale };
                // Integral of 1 / sqrt(g * depth) over a beach of constant slope.
                s.travel = 2.0f / (Slope * std::sqrt(Gravity)) * (std::sqrt(std::max(distance, -30.0f) * Slope + 4.0f) - 2.0f);
                s.along = (p[0] + p[1] * 0.7f) * 0.0021f;
                s.offset = 0.22f * std::sin(p[0] * 0.0016f + 1.3f) + 0.22f * std::sin(p[1] * 0.0019f);
                // Swell bends around a coast, so the lee side only gets less.
                s.exposure = 0.74f + 0.26f * (s.toShore[0] * wind_[0] + s.toShore[1] * wind_[1]);
                const float carried = 58.0f * smooth(500.0f, 150.0f, distance) * smooth(-60.0f, 60.0f, distance);
                drift_[cell] = { wind_[0] * weather_.drift * open_[cell] + s.toShore[0] * carried, wind_[1] * weather_.drift * open_[cell] + s.toShore[1] * carried };
                surf_.push_back(s);
            }
        }

        // One step. High groups pass near the given position.
        const std::vector<float> &update(float seconds, float x, float z) {
            seconds_ += seconds;
            const auto &open = swell_.update(seconds_);
            for (int32_t cell = 0; cell < Cells; ++cell) height_[cell] = open[cell] * open_[cell];
            addGroup(x, z);
            moveFoam(seconds);
            breakCrests(seconds);
            addSurf();
            return height_;
        }

        const std::vector<float> &foam() const { return foam_; }
        std::array<float, 2> wind() const { return wind_; }
        size_t surfCells() const { return surf_.size(); }
        bool groupActive() const { return group_.active; }
        std::shared_ptr<const Wr64OceanFoam> publishable() const {
            auto out = std::make_shared<Wr64OceanFoam>();
            out->cells.resize(Cells);
            for (int32_t cell = 0; cell < Cells; ++cell) out->cells[cell] = uint8_t(std::clamp(foam_[cell], 0.0f, 1.0f) * 255.0f);
            out->wind = wind_; out->drift = weather_.drift; out->storm = weather_.storm;
            return out;
        }
    };
}
