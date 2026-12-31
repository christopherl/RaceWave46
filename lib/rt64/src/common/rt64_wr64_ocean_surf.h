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
            float surfHeight = SurfHeight, surfReach = SurfReach;
            float capLimit = 2.75f;     // How much sharper than usual a crest is when it topples.
            float capLife = 3.2f;       // Seconds.
            float drift = 26.0f;        // Of the foam with the wind, units per second.
            float groupHeight = 26.0f, groupSpread = 16.0f;
            float pause = 8.0f, pauseSpread = 16.0f; // Seconds between groups.
            float coastShare = 0.12f, coastReach = 950.0f; // Swell left at the shore.
            bool rollers = false;       // Single waves ahead of the player instead of groups.
            float rollerWide = 420.0f;  // Half the length of their crest: there is a way around.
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
        // Water to race on: a low, long swell from one side that a craft can be
        // steered on as on the game's own, and single high waves in between.
        static Weather gentle(double height, double longest, double shortest, float high, float highSpread, float wide) {
            Weather w;
            w.sea.height = height; w.sea.longest = longest; w.sea.shortest = shortest;
            w.sea.choppiness = 0.45; w.sea.focus = 3.0;
            w.surfHeight = 24.0f; w.surfReach = 800.0f;
            w.rollers = true; w.groupHeight = high; w.groupSpread = highSpread; w.rollerWide = wide;
            w.pause = 2.0f; w.pauseSpread = 2.6f;
            return w;
        }
        // The sea of each course, by the game's own numbers.
        static Weather of(uint32_t course) {
            Weather w;
            switch (course) {
            case 0: return gentle(5.0, 1900.0, 460.0, 56.0f, 18.0f, 330.0f); // Dolphin Park.
            case 1: // Sunny Beach: a light breeze, low breakers.
                w = gentle(3.6, 1700.0, 440.0, 44.0f, 14.0f, 310.0f);
                w.surfHeight = 18.0f; w.pause = 2.4f; w.pauseSpread = 3.0f;
                return w;
            case 2: return gentle(4.8, 2300.0, 520.0, 56.0f, 19.0f, 350.0f); // Sunset Bay: long evening swell.
            case 3: return stormy();
            case 4: // Drake Lake: ripples on a still lake, nothing that breaks.
                w.sea.longest = 800.0; w.sea.shortest = 210.0; w.sea.height = 1.8; w.sea.choppiness = 0.3; w.surf = false;
                w.capLimit = 99.0f; w.groupHeight = 0.0f; w.groupSpread = 0.0f; w.coastShare = 0.4f; w.coastReach = 300.0f;
                return w;
            case 5: // Port Blue: what gets past the walls of the harbor.
                w = gentle(4.0, 1300.0, 400.0, 42.0f, 14.0f, 230.0f);
                w.surf = false; w.coastShare = 0.4f; w.coastReach = 300.0f;
                return w;
            case 6: // Twilight City: night wind over the canals.
                w = gentle(3.0, 1300.0, 400.0, 36.0f, 12.0f, 220.0f);
                w.surf = false; w.coastShare = 0.3f; w.coastReach = 300.0f;
                return w;
            case 7: // Southern Island: the open ocean rolls onto the reef.
                w = gentle(6.5, 2200.0, 520.0, 58.0f, 16.0f, 360.0f);
                w.surfHeight = 28.0f; w.pause = 1.8f; w.pauseSpread = 2.4f;
                return w;
            case 8: // Glacier Coast: slow, heavy, round swell between the floes.
                w = gentle(4.4, 2300.0, 560.0, 52.0f, 17.0f, 340.0f);
                w.surf = false; w.coastShare = 0.3f; w.coastReach = 500.0f;
                return w;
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
        std::vector<Point> place_, shore_; // Where the cells lie on the course, and its shoreline.
        std::vector<float> ground_, above_, nearest_; // Height of the ground, the same above the water, squared way to the shore.
        std::vector<uint32_t> nearestShore_;
        std::vector<int32_t> waiting_;
        std::vector<uint8_t> queued_;

        struct Group { bool active = false; double start = 0.0; float x = 0, z = 0, dx = 0, dz = 0, height = 0, wave = 0, life = 0; };
        Group group_;
        double nextGroup_ = 7.0;

        struct Roller { bool active = false; double start = 0.0; float x = 0, z = 0, dx = 0, dz = 0, height = 0, wave = 0, wide = 0, speed = 0; };
        static constexpr float RollerLife = 10.0f, RollerRise = 2.0f, RollerMeets = 3.6f;
        std::array<Roller, 6> rollers_{};
        std::vector<Point> makers_;    // Where the game raises high waves of its own.
        Point player_{}, course_{};    // Where the player is and how fast, units per second.
        bool known_ = false;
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
                const float wanted = weather_.surfHeight * (0.45f + 0.55f * own) * set * patch * s.exposure * smooth(weather_.surfReach, 420.0f, s.distance);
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

        void followPlayer(float seconds, float x, float z) {
            const bool sound = std::isfinite(x) && std::isfinite(z);
            const float vx = (x - player_[0]) / seconds, vz = (z - player_[1]) / seconds;
            if (!sound || !known_ || !(vx * vx + vz * vz < 2500.0f * 2500.0f)) course_ = {};
            else { course_[0] += (vx - course_[0]) * 0.12f; course_[1] += (vz - course_[1]) * 0.12f; }
            known_ = sound;
            if (sound) player_ = { x, z };
        }
        // A wave that will lie across the player's way in a few seconds: early
        // enough to be seen, and short enough to go around or to take at an end.
        void launchRoller() {
            const auto free = std::find_if(rollers_.begin(), rollers_.end(), [](const Roller &r) { return !r.active; });
            if (!known_ || seconds_ < nextGroup_ || free == rollers_.end()) return;
            nextGroup_ = seconds_ + 0.5;
            const float pace = std::hypot(course_[0], course_[1]);
            for (int attempt = 0; attempt < 6; ++attempt) {
                Roller r;
                r.wide = weather_.rollerWide * (0.85f + 0.35f * uniform());
                r.wave = (700.0f + 0.9f * weather_.rollerWide) * (0.9f + 0.2f * uniform());
                r.height = weather_.groupHeight + weather_.groupSpread * uniform();
                r.speed = 0.55f * std::sqrt(Gravity * r.wave / 6.2831853f);
                const float turn = std::atan2(wind_[1], wind_[0]) + (uniform() - 0.5f) * 0.8f;
                r.dx = std::cos(turn); r.dz = std::sin(turn);
                // Beside the way as often as on it.
                const float aside = (uniform() * 2.0f - 1.0f) * 1.2f * r.wide, meets = RollerMeets * (0.85f + 0.4f * uniform());
                const Point ahead = pace > 60.0f ? Point{ course_[0] / pace, course_[1] / pace } : Point{ r.dx, r.dz };
                const float reach = std::max(pace * meets, 1500.0f);
                const float tx = player_[0] + ahead[0] * reach - ahead[1] * aside, tz = player_[1] + ahead[1] * reach + ahead[0] * aside;
                const int row = int(std::lround(tz / 55.42562584f)), column = int(std::lround(tx / 64.0f + float(row) * 0.5f));
                if (open_[Wr64OceanSwell::cell(column, row)] < 0.75f) continue; // Too close to the shore.
                const auto close = [&](float x, float z, float reach) { return std::hypot(x - tx, z - tz) < reach; };
                if (std::any_of(makers_.begin(), makers_.end(), [&](const Point &m) { return close(m[0], m[1], 1500.0f); })) continue;
                // Never two on top of each other.
                if (std::any_of(rollers_.begin(), rollers_.end(), [&](const Roller &o) {
                    const float then = float(seconds_ - o.start) + meets;
                    return o.active && then < RollerLife && close(o.x + o.dx * o.speed * then, o.z + o.dz * o.speed * then, 1300.0f);
                })) continue;
                r.x = tx - r.dx * r.speed * meets; r.z = tz - r.dz * r.speed * meets;
                r.start = seconds_; r.active = true;
                *free = r;
                nextGroup_ = seconds_ + weather_.pause + weather_.pauseSpread * uniform();
                return;
            }
        }
        void addRollers() {
            launchRoller();
            for (Roller &r : rollers_) {
                if (!r.active) continue;
                const float age = float(seconds_ - r.start);
                if (age >= RollerLife) { r.active = false; continue; }
                const float grown = smooth(0.0f, RollerRise, age) * smooth(RollerLife, RollerLife - 3.5f, age);
                const float gx = r.x + r.dx * r.speed * age, gz = r.z + r.dz * r.speed * age;
                const float k = 6.2831853f / r.wave, narrow = 0.42f * r.wave;
                const float far = std::max(1.35f * r.wide, 2.6f * narrow) * 1.2f;
                const int row0 = int(std::lround(gz / 55.42562584f)), rows = int(far / 55.0f) + 1, span = int(far / 64.0f) + 1;
                for (int row = row0 - rows; row <= row0 + rows; ++row) {
                    const int column0 = int(std::lround(gx / 64.0f + float(row) * 0.5f));
                    for (int column = column0 - span; column <= column0 + span; ++column) {
                        const auto p = Wr64OceanSwell::position(column, row);
                        const float dx = p[0] - gx, dz = p[1] - gz, b = dz * r.dx - dx * r.dz;
                        // The ends of the crest lag behind.
                        const float a = dx * r.dx + dz * r.dz + b * b / 2600.0f;
                        const float side = b / r.wide, end = side * side * side * side;
                        if (end > 4.0f || std::fabs(a) > 2.6f * narrow) continue;
                        const size_t cell = Wr64OceanSwell::cell(column, row);
                        const float crest = std::exp(-a * a / (narrow * narrow)) * std::cos(k * a), size = grown * std::exp(-end) * open_[cell];
                        height_[cell] += r.height * size * crest;
                        // White along the top, so it shows from afar.
                        const float white = smooth(0.80f, 0.97f, crest) * smooth(0.25f, 0.7f, size) * (0.8f + 0.2f * scatter(int32_t(cell)));
                        foam_[cell] = std::max(foam_[cell], white);
                    }
                }
            }
        }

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
            rollers_ = {}; known_ = false; course_ = {};
        }

        // ground(x, z): height of the course there, minus infinity if unknown
        // (deep). The grid wraps, so each cell takes the place nearest the
        // middle of the course.
        template <typename Ground> void coast(Ground &&ground, float level, float middleX, float middleZ) {
            constexpr float periods[3][2] = {{12288.0f, -7094.48f}, {0.0f, 14188.96f}, {12288.0f, 7094.48f}};
            place_.resize(Cells);
            ground_.resize(Cells);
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
                place_[cell] = p;
                ground_[cell] = ground(p[0], p[1]);
            }
            tide(level);
        }

        // The same course with its water at another level. The tide of Southern
        // Island moves with every step, so this has to be quick.
        void tide(float level) {
            if (ground_.empty()) return;
            const auto &place = place_;
            auto &above = above_;
            auto &shore = shore_;
            above.resize(Cells);
            shore.clear();
            nearest_.assign(Cells, 1.0e12f);
            nearestShore_.assign(Cells, 0);
            waiting_.clear();
            queued_.assign(Cells, 0);
            const auto offer = [&](int32_t cell, uint32_t point) {
                const float dx = shore[point][0] - place[cell][0], dz = shore[point][1] - place[cell][1], square = dx * dx + dz * dz;
                if (square >= nearest_[cell] || square > (SurfReach + 200.0f) * (SurfReach + 200.0f)) return;
                nearest_[cell] = square;
                nearestShore_[cell] = point;
                if (!queued_[cell]) { queued_[cell] = 1; waiting_.push_back(cell); }
            };
            for (int32_t cell = 0; cell < Cells; ++cell) above[cell] = ground_[cell] - level;
            for (int32_t cell = 0; cell < Cells; ++cell) for (int i = 0; i < 6; i += 2) {
                const int32_t other = beside_[cell][i];
                const float a = above[cell], b = above[other];
                if (!std::isfinite(a) || !std::isfinite(b) || (a < 0.0f) == (b < 0.0f)) continue;
                const float t = a / (a - b);
                const float dx = place[other][0] - place[cell][0], dz = place[other][1] - place[cell][1];
                if (dx * dx + dz * dz >= 10000.0f) continue;
                shore.push_back({ place[cell][0] + dx * t, place[cell][1] + dz * t });
                offer(cell, uint32_t(shore.size() - 1));
                offer(other, uint32_t(shore.size() - 1));
            }
            surf_.clear();
            open_.assign(Cells, 1.0f);
            drift_.assign(Cells, { wind_[0] * weather_.drift, wind_[1] * weather_.drift });
            if (shore.empty()) return;
            // Each cell tells its neighbors which piece of shore it is closest to.
            for (size_t next = 0; next < waiting_.size(); ++next) {
                const int32_t cell = waiting_[next];
                queued_[cell] = 0;
                for (int32_t other : beside_[cell]) offer(other, nearestShore_[cell]);
            }
            for (int32_t cell = 0; cell < Cells; ++cell) {
                const Point p = place[cell];
                const float nearest = nearest_[cell];
                const Point to = nearest < 1.0e12f ? Point{ shore[nearestShore_[cell]][0] - p[0], shore[nearestShore_[cell]][1] - p[1] } : Point{};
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
            if (weather_.rollers) { followPlayer(seconds, x, z); addRollers(); }
            else addGroup(x, z);
            moveFoam(seconds);
            breakCrests(seconds);
            addSurf();
            return height_;
        }

        // Places the high waves keep away from, because the game has its own there.
        void keepClear(std::vector<std::array<float, 2>> places) { makers_ = std::move(places); }
        const std::vector<float> &foam() const { return foam_; }
        std::array<float, 2> wind() const { return wind_; }
        size_t surfCells() const { return surf_.size(); }
        bool groupActive() const { return group_.active; }
        int rollersActive() const { return int(std::count_if(rollers_.begin(), rollers_.end(), [](const Roller &r) { return r.active; })); }
        std::shared_ptr<const Wr64OceanFoam> publishable() const {
            auto out = std::make_shared<Wr64OceanFoam>();
            out->cells.resize(Cells);
            for (int32_t cell = 0; cell < Cells; ++cell) out->cells[cell] = uint8_t(std::clamp(foam_[cell], 0.0f, 1.0f) * 255.0f);
            out->wind = wind_; out->drift = weather_.drift; out->storm = weather_.storm;
            return out;
        }
    };
}
