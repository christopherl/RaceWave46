#include "wr64_crater.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

using namespace wr64::crater;
namespace {
int failures = 0;
void check(bool good, const char* what, int at = -1) {
    if (good) return;
    std::printf("FAILED: %s (%d)\n", what, at);
    if (++failures > 30) std::exit(1);
}
const Course course = build();

// As the game looks for walls: through the grid, sixteen units deep.
Point push(Point p, bool& hit, bool shores = true, bool bars = false) { // Either the shores or the ramp.
    const auto& g = course.wallGrid;
    const int x = int(p[0]) - g.header[0], z = int(p[2]) - g.header[3];
    if (x < 0 || z < 0 || x >= g.header[2] || z >= g.header[5]) return p;
    const size_t cell = size_t((x >> g.header[11]) | ((z >> g.header[13]) << g.header[7]));
    for (size_t at = size_t(g.cells[cell]); g.lists[at]; ++at) {
        if ((size_t(g.lists[at]) <= course.walls.size() - 3) != shores) continue;
        if (std::any_of(course.channels.begin(), course.channels.end(), [&](const Channel& c) { return size_t(g.lists[at]) - 1 == c.barWalls[0] || size_t(g.lists[at]) - 1 == c.barWalls[1]; }) != bars) { if (!bars) continue; }
        const auto& w = course.walls[size_t(g.lists[at]) - 1].values;
        const float deep = (w[0] - p[0]) * w[2] + (w[1] - p[2]) * w[3], along = (p[0] - w[0]) * w[4] + (p[2] - w[1]) * w[5];
        if (deep > 0 && deep < 16 && along > 0 && along < w[6]) { hit = true; p[0] += w[2] * deep; p[2] += w[3] * deep; }
    }
    return p;
}
// Whether a point lies within a shore or no farther beyond it than a wall is deep.
bool within(Point p, const std::vector<Point>& ring) {
    bool inside = false;
    float nearest = 1e9f;
    for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const Point &a = ring[i], &b = ring[j];
        if ((a[2] > p[2]) != (b[2] > p[2]) && p[0] < (b[0] - a[0]) * (p[2] - a[2]) / (b[2] - a[2]) + a[0]) inside = !inside;
        const float x = b[0] - a[0], z = b[2] - a[2], t = std::clamp(((p[0] - a[0]) * x + (p[2] - a[2]) * z) / (x * x + z * z), 0.0f, 1.0f);
        nearest = std::min(nearest, std::hypot(p[0] - a[0] - x * t, p[2] - a[2] - z * t));
    }
    return &ring == &course.outer ? inside || nearest < 16 : inside && nearest >= 16;
}
}

// Whether a place is taken by a rock, or by a boulder that has come down.
bool blocked(Point p, float beyond) {
    for (const auto& rock : course.rocks) if (std::hypot(p[0] - rock.at[0], p[2] - rock.at[2]) < rock.wide * 1.25f + beyond) return true;
    for (const auto& fall : course.falls) if (std::hypot(p[0] - fall.large[0], p[2] - fall.large[2]) < 370 + beyond) return true;
    return false;
}

int main() {
    const size_t n = course.middle.size();
    check(course.walls.size() > n && course.walls.size() <= 255, "walls fit the lists of the game", int(course.walls.size()));
    check(course.buoys.size() <= 64, "room for the buoys", int(course.buoys.size()));
    const auto first = course.buoys.front().values;
    check(first[0] == 4300 && first[1] == 2000 && first[2] == 3 && std::abs(first[3] - 180) < 5, "starts where the host does", first[3]);
    check(course.wallGrid.lists.size() < 32768 && course.wallGrid.cells.size() == size_t(course.wallGrid.header[6] * course.wallGrid.header[8]), "grid of the walls");
    std::set<int> used(course.wallGrid.lists.begin(), course.wallGrid.lists.end());
    check(used.size() == course.walls.size() + 1, "every wall lies in some square");

    // The way is free, and no straight way out of it misses the shore.
    for (size_t i = 0; i < n; ++i) for (int part = 0; part < 4; ++part) {
        const size_t j = (i + 1) % n;
        if ((course.inner[i] == course.shore[i]) != (course.inner[j] == course.shore[j])) continue; // An opening.
        const float s = float(part) / 4;
        const auto between = [&](const std::vector<Point>& line) { Point p; for (size_t k = 0; k < 3; ++k) p[k] = line[i][k] + (line[j][k] - line[i][k]) * s; return p; };
        const Point a = between(course.inner), b = between(course.outer);
        const float wide = std::hypot(b[0] - a[0], b[2] - a[2]);
        check(wide > 640, "wide enough to race", int(i));
        for (float t = 0.05f; t < 0.96f; t += 0.05f) {
            const Point p = {a[0] + (b[0] - a[0]) * t, 0, a[2] + (b[2] - a[2]) * t};
            if (blocked(p, 20)) continue;
            bool hit = false;
            push(p, hit);
            check(!hit, "open water", int(i));
        }
        for (float side : {-1.0f, 1.0f}) {
            Point p = {(a[0] + b[0]) / 2, 0, (a[2] + b[2]) / 2};
            const float dx = (b[0] - a[0]) / wide * side, dz = (b[2] - a[2]) / wide * side;
            // About 140 km/h at 20 steps a second is far below twelve units a step at the hull's points.
            for (int step = 0; step < 300; ++step) { bool hit = false; p = push({p[0] + dx * 12, 0, p[2] + dz * 12}, hit); }
            check(within(p, course.outer) && !within(p, course.shore), "the shore holds", int(i));
        }
    }
    for (const auto& w : course.walls) check(std::abs(std::hypot(w.values[2], w.values[3]) - 1) < 1e-3f && std::abs(w.values[4] - w.values[3]) < 1e-3f && std::abs(w.values[5] + w.values[2]) < 1e-3f, "directions of a wall");

    // Rocks: nobody gets in, and around each there is room to pass.
    check(course.rocks.size() >= 10 && course.falls.size() == 4, "rocks and boulders");
    const auto shut = [&](Point at, float wide, const char* what, int index) {
        for (int turn = 0; turn < 36; ++turn) for (float aside : {-0.6f, 0.0f, 0.6f}) {
            const float x = std::cos(float(turn) * 0.1745f), z = std::sin(float(turn) * 0.1745f);
            Point p = {at[0] - x * wide * 2.4f - z * aside * wide, 0, at[2] - z * wide * 2.4f + x * aside * wide};
            for (int step = 0; step < 60; ++step) { bool hit = false; p = push({p[0] + x * 12, 0, p[2] + z * 12}, hit); check(std::hypot(p[0] - at[0], p[2] - at[2]) > wide * 0.72f, what, index * 100 + turn); }
        }
    };
    for (size_t i = 0; i < course.rocks.size(); ++i) {
        const auto& rock = course.rocks[i];
        shut(rock.at, rock.wide, "a rock is solid", int(i));
        check(within(rock.at, course.outer) && !within(rock.at, course.shore), "a rock stands in the water", int(i));
        for (size_t k = 0; k < i; ++k) {
            const float gap = std::hypot(rock.at[0] - course.rocks[k].at[0], rock.at[2] - course.rocks[k].at[2]) - 1.25f * (rock.wide + course.rocks[k].wide);
            if (gap < 700) std::printf("rocks %zu and %zu: %.0f apart\n", k, i, gap);
            check(gap > 250, "room between two rocks", int(k * 100 + i));
        }
        for (const auto& buoy : course.buoys) check(std::hypot(rock.at[0] - buoy.values[0], rock.at[2] - buoy.values[1]) > rock.wide + 130, "a buoy is free", int(i));
    }
    for (const auto& fall : course.falls) {
        { // From the water nobody gets into it, and whoever pushes along the shore slides past.
            const size_t i = size_t(fall.at);
            const Point& m = course.middle[i];
            for (float side = -500; side < 501; side += 50) {
                const Point way = {course.middle[i + 1][0] - m[0], 0, course.middle[i + 1][2] - m[2]};
                const float l = std::hypot(way[0], way[2]), dx = fall.large[0] - m[0] - way[0] / l * side, dz = fall.large[2] - m[2] - way[2] / l * side, d = std::hypot(dx, dz);
                Point p = {m[0] + way[0] / l * side, 0, m[2] + way[2] / l * side};
                for (int step = 0; step < 100; ++step) { bool hit = false; p = push({p[0] + dx / d * 12, 0, p[2] + dz / d * 12}, hit); check(std::hypot(p[0] - fall.large[0], p[2] - fall.large[2]) > LargeSize * 0.70f, "a boulder is solid", int(i)); }
            }
            const Point a = course.outer[i - 3], b = course.outer[i + 4], c = course.middle[i - 3];
            Point p = {a[0] + (c[0] - a[0]) * 0.1f, 0, a[2] + (c[2] - a[2]) * 0.1f};
            const float l = std::hypot(b[0] - a[0], b[2] - a[2]), x = (b[0] - a[0]) / l, z = (b[2] - a[2]) / l;
            for (int step = 0; step < 300; ++step) { bool hit = false; p = push({p[0] + x * 12, 0, p[2] + z * 12}, hit); }
            check((p[0] - fall.large[0]) * x + (p[2] - fall.large[2]) * z > 400, "slides past the boulder", int(i));
        }
        const Point a = course.inner[size_t(fall.at)], b = course.middle[size_t(fall.at)];
        const float reach = std::hypot(a[0] - b[0], a[2] - b[2]), far = std::hypot(fall.large[0] - a[0], fall.large[2] - a[2]) - LargeSize * 1.12f;
        std::printf("boulder at %d: %.0f left beside it, half %.0f\n", fall.at, far, reach);
        check(far > 480, "a way past the boulder", fall.at);
        for (const Point& at : {fall.large, fall.small}) check(within(at, course.outer) && !within(at, course.shore), "it strikes water", fall.at);
        check(!within(fall.from, course.outer), "it comes from the shore", fall.at);
        for (size_t k = 0; k + 1 < course.buoys.size(); ++k) { // Nor does it lie on the line from mark to mark.
            const auto &p = course.buoys[k].values, &q = course.buoys[k + 1].values;
            const float x = float(q[0] - p[0]), z = float(q[1] - p[1]), t = std::clamp(((fall.large[0] - p[0]) * x + (fall.large[2] - p[1]) * z) / (x * x + z * z), 0.0f, 1.0f);
            check(std::hypot(fall.large[0] - p[0] - x * t, fall.large[2] - p[1] - z * t) > 1.12f * LargeSize + 90, "beside the racing line", fall.at);
        }
        for (const auto& buoy : course.buoys) check(std::hypot(fall.large[0] - buoy.values[0], fall.large[2] - buoy.values[1]) > LargeSize + 100, "a buoy beside the boulder", fall.at);
        for (bool stays : {true, false}) for (float water : {0.0f, -90.0f}) {
            Point last = fall_place(fall.from, fall.large, stays, 0, water);
            for (float t = 0.05f; t < 12; t += 0.05f) {
                const Point p = fall_place(fall.from, fall.large, stays, t, water);
                check(std::hypot(p[0] - last[0], p[1] - last[1], p[2] - last[2]) < 90, "falls without a leap", int(t * 20));
                last = p;
            }
            check(stays ? last[1] == std::min(LargeRests, water) && last[1] + 0.8f * LargeSize > water + 40 : last[1] + SmallSize < -200, "stays or is gone", stays);
        }
    }
    for (const auto& fall : course.falls) { // Who comes at full speed, some 1050 units a second, sees it strike far ahead, and no rock hides it.
        float way = 0;
        for (int k = 0; k < fall.ahead; ++k) { const Point &a = course.middle[(size_t(fall.at - k - 1) + n) % n], &b = course.middle[(size_t(fall.at - k) + n) % n]; way += std::hypot(b[0] - a[0], b[2] - a[2]); }
        const float left = way - 1050 * FallHits;
        std::printf("boulder at %d begins %.0f and strikes %.0f ahead\n", fall.at, way, left);
        check(left > 1900 && left < 3400, "it gives warning", fall.at);
        const Point from = course.middle[(size_t(fall.at - fall.ahead) + n) % n], to = fall.large;
        for (float t = 0; t < 1; t += 0.01f) check(!within({from[0] + (to[0] - from[0]) * t, 0, from[2] + (to[2] - from[2]) * t}, course.shore), "in plain sight", fall.at);
    }
    // The gate: whoever leaves the ramp gets down in time, without a leap, and is under all through it.
    {
        const float gate = 600;
        for (float past = 0; past < gate + DiveBehind; past += 10) {
            check(past < 70 || dive_line(past, gate) - dive_line(past + 10, gate) < 13, "down without a leap", int(past));
            if (past > gate - 160) check(dive_line(past, gate) < -38, "under the rock", int(past));
        }
    }
    // The wave at the bar is there when a rider is, whenever they come and at any racing speed.
    for (const Channel& channel : course.channels) if (!channel.gate) for (float pace : {800.0f, 950.0f, 1100.0f}) for (double start = 0; start < SurgeEvery; start += 0.25) for (int laps = 0; laps < 3; ++laps) {
        const float bar = channel.run[size_t(channel.bar)];
        double seconds = start; bool over = false; float before = surge(bar, bar, seconds, laps), leap = 0;
        for (float along = -1800; along < bar + 30; along += pace / 20) {
            seconds += surge_rate(seconds, along, pace, bar) / 20;
            const float now = surge(bar, bar, seconds, laps); leap = std::max(leap, std::fabs(now - before)); before = now;
            if (std::fabs(along - bar) < CarryNear && now > CarryShare * surge_crest(laps)) over = true;
        }
        check(over, "a wave for who comes", int(pace) * 10 + laps);
        // Who stands before it is taken along by the next one.
        seconds = start; bool taken = false;
        for (double t = 0; t < SurgeEvery + 0.1; t += 0.05) { seconds += surge_rate(seconds, bar - 200, 0, bar) / 20; taken |= surge(bar, bar, seconds, laps) > CarryShare * surge_crest(laps); }
        check(taken, "nobody is stuck before the bar", laps);
    }
    for (int laps = 0; laps < 3; ++laps) { check(fall_high(laps + 1) >= fall_high(laps) && fall_high(laps) < 90, "its waves grow", laps);
        for (float t = 0; t < 5.2f; t += 0.05f) for (float away = 0; away < 2000; away += 32) {
            const float high = fall_high(laps), wave = fall_wave(away, t, high);
            check(std::abs(wave) <= high * 1.1f && std::abs(fall_wave(away + 32, t, high) - wave) / 32 < 0.33f && std::abs(fall_wave(away, t + 0.05f, high) - wave) < 16, "a wave to ride", int(away));
        } }

    // Channels: free but for the bar, which closes them; shorter than the lap.
    for (const Channel& channel : course.channels) {
        float lap = 0;
        for (int i = channel.first; i < channel.last; ++i) lap += std::hypot(course.middle[i + 1][0] - course.middle[i][0], course.middle[i + 1][2] - course.middle[i][2]);
        std::printf("channel %.0f instead of %.0f\n", channel.run.back(), lap);
        check(lap - channel.run.back() > 700, "worth it", channel.first);
        for (size_t i = 1; i + 2 < channel.way.size(); ++i) for (float t = 0; t < 1; t += 0.1f) {
            const Point p = {channel.way[i][0] + (channel.way[i + 1][0] - channel.way[i][0]) * t, 0, channel.way[i][2] + (channel.way[i + 1][2] - channel.way[i][2]) * t};
            bool hit = false; push(p, hit);
            check(!hit && !within(p, course.shore) && within(p, course.outer), "a free channel", int(i * 10 + t * 10));
        }
        const size_t k = size_t(channel.bar);
        for (float side = -0.45f; side < 0.46f; side += 0.1f) for (bool closed : {false, true}) {
            Point way = {channel.way[k + 1][0] - channel.way[k - 1][0], 0, channel.way[k + 1][2] - channel.way[k - 1][2]};
            const float l = std::hypot(way[0], way[2]); way[0] /= l; way[2] /= l;
            Point p = {channel.way[k][0] - way[0] * 200 + way[2] * side * channel.wide, 0, channel.way[k][2] - way[2] * 200 - way[0] * side * channel.wide};
            for (int step = 0; step < 40; ++step) { bool hit = false; p = push({p[0] + way[0] * 12, 0, p[2] + way[2] * 12}, hit, true, closed); }
            const float past = (p[0] - channel.way[k][0]) * way[0] + (p[2] - channel.way[k][2]) * way[2];
            check(closed ? past < 0 : past > 100, "the bar", int(side * 100));
        }
        // Who has failed gets out: from anywhere before the closed bar a free way leads to the lap.
        {
            const auto& e = channel.exit;
            const Point in = {(e[0][0] + e[2][0]) / 2, 0, (e[0][2] + e[2][2]) / 2}, out = {(e[1][0] + e[3][0]) / 2, 0, (e[1][2] + e[3][2]) / 2};
            const float far = std::hypot(out[0] - in[0], out[2] - in[2]);
            const Point way = {(out[0] - in[0]) / far, 0, (out[2] - in[2]) / far};
            for (size_t c = 0; c < 2; ++c) {
                const float wide = std::abs((e[c][0] - e[c + 2][0]) * way[2] - (e[c][2] - e[c + 2][2]) * way[0]);
                std::printf("way back: %.0f wide, %.0f long\n", wide, far);
                check(wide > 270, "a wide way back", int(wide));
            }
            Point lap{}; float near = 1e9f;
            for (const Point& m : course.middle) if (const float d = std::hypot(m[0] - out[0], m[2] - out[2]); d < near) { near = d; lap = m; }
            Point along = {channel.way[k][0] - channel.way[k - 1][0], 0, channel.way[k][2] - channel.way[k - 1][2]};
            const float l = std::hypot(along[0], along[2]); along[0] /= l; along[2] /= l;
            for (float side = -0.4f; side < 0.41f; side += 0.1f) {
                Point p = {channel.way[k][0] - along[0] * 70 + along[2] * side * channel.wide, 0, channel.way[k][2] - along[2] * 70 - along[0] * side * channel.wide};
                for (const Point& goal : {in, out, lap}) for (int step = 0; step < 400; ++step) {
                    const float d = std::hypot(goal[0] - p[0], goal[2] - p[2]);
                    if (d < 40) break;
                    bool hit = false; p = push({p[0] + (goal[0] - p[0]) / d * 12, 0, p[2] + (goal[2] - p[2]) / d * 12}, hit, true, true);
                }
                check(std::hypot(p[0] - lap[0], p[2] - lap[2]) < 60, "a way back to the lap", int(side * 100));
            }
            for (float t = 0; t < 1; t += 0.02f) for (float side : {-90.0f, 0.0f, 90.0f}) {
                bool hit = false; push({in[0] + (out[0] - in[0]) * t + way[2] * side, 0, in[2] + (out[2] - in[2]) * t - way[0] * side}, hit, true, true);
                check(!hit, "the way back is free", int(t * 100));
            }
        }
        const float bar = channel.run[k];
        if (channel.gate) {
            check(!dives(-16, 0) && dives(-26, 0) && !dives(-100, -90) && dives(-112, -90), "only under water", 0);
            const Point end = {(course.ramp[2][0] + course.ramp[3][0]) / 2, 0, (course.ramp[2][2] + course.ramp[3][2]) / 2};
            const float far = std::hypot(channel.way[k][0] - end[0], channel.way[k][2] - end[2]);
            check(far > 450 && far < 750, "room to jump before the gate", int(far));
            check(!course.lip.quads.empty(), "a lip");
            continue;
        }
        for (int laps = 0; laps < 4; ++laps) {
            float high = 0, low = 1e9f, open = 0;
            for (float t = 0; t < SurgeEvery * 2; t += 0.05f) { const float y = surge(bar, bar, t, laps) + float(tide(laps)); high = std::max(high, y); low = std::min(low, y); open += clears(y) ? 0.05f : 0; }
            std::printf("lap %d: water at the bar %.0f to %.0f, open %.2f s of %.1f\n", laps + 1, low, high, open / 2, SurgeEvery);
            check(!clears(low) && clears(high), "closed at rest, open on a crest", laps);
            check(!clears(float(tide(laps)) + 10, 100) && !clears(5.0f, 140) && (tide(laps) == 0 || !clears(low, 9999)) && clears(high - 20, 9999), "waiting helps, a wave is still needed", laps);
            check(high - tide(laps) < 125, "fits the water of the game", laps);
        }
        for (float s = -100; s < bar + 480; s += 10) check(std::abs(surge(s + 10, bar, 1, 2) - surge(s, bar, 1, 2)) < 14, "no step in the water", int(s));
    }

    // The ramp: the middle of each triangle lies on it, a point beside it does not.
    check(course.faces.size() == 2, "a ramp");
    for (const auto& f : course.faces) {
        const auto& v = f.values;
        check(v[4] > 0.8f && v[15] < 0, "a face looks up");
        const float across = std::hypot(v[12], v[14]);
        const Point on = {v[0] + v[12] * -v[15] * 0.6f, v[1] + v[13] * -v[15] * 0.6f, v[2] + v[14] * -v[15] * 0.6f};
        const auto side = [&](const Point& p, size_t k) { return (v[0] - p[0]) * v[k] + (v[1] - p[1]) * v[k + 1] + (v[2] - p[2]) * v[k + 2]; };
        const float end = side(on, 12);
        check(across > 0.5f && end < 0 && end > v[15] && std::abs(side(on, 3)) < 0.5f, "a point of the ramp");
    }
    // From the water nobody gets below the ramp; its top is free.
    for (size_t k = 1; k < 4; ++k) for (float s = 0.45f; s < 0.96f; s += 0.05f) {
        const auto &from = course.ramp[k], &to = course.ramp[(k + 1) % 4];
        Point core{}; for (const auto& c : course.ramp) for (size_t m = 0; m < 3; ++m) core[m] += c[m] / 4;
        const float t = k == 1 ? s : 1 - s;
        const Point edge = {from[0] + (to[0] - from[0]) * t, 0, from[2] + (to[2] - from[2]) * t};
        const float far = std::hypot(core[0] - edge[0], core[2] - edge[2]), dx = (core[0] - edge[0]) / far, dz = (core[2] - edge[2]) / far;
        Point p = {edge[0] - dx * 100, 0, edge[2] - dz * 100}; bool stopped = false;
        for (int step = 0; step < 12; ++step) { bool hit = false; p = push({p[0] + dx * 12, 0, p[2] + dz * 12}, hit, false); stopped |= hit; }
        check(stopped, "the ramp is closed", int(k * 100 + s * 100));
        bool hit = false; push({core[0], 0, core[2]}, hit, false); check(!hit, "the top of the ramp is free");
    }
    for (float water : {0.0f, -90.0f}) for (const auto& w : ramp_sides(course.ramp, water)) check(w.values[6] > 300 && w.values[6] < 900, "length of a side", int(w.values[6]));
    for (int laps = -1; laps < 9; ++laps) check(tide(laps + 1) <= tide(laps) && tide(laps) > -105, "the water sinks and stays above the foot of the ramp", laps);
    for (int laps = 0; laps < 4; ++laps) for (size_t k = 0; k < 3; ++k) check(smoke(laps + 1).light[k] <= smoke(laps).light[k] && smoke(laps + 1).air[k] <= smoke(laps).air[k], "the smoke darkens the day", laps);
    // No light may run over: basalt is gray or, by the lava, red.
    for (const Grove& grove : course.rock) for (const auto& quad : grove.quads) for (const auto& v : quad)
        check(v.color[1] <= v.color[0] + 24, "color of the rock", v.color[1]);
    // Bats hang below the roof, over the water, and fly away without leaping.
    const auto& colony = course.colony;
    check(colony.bats.size() == course.roosts.size() && !colony.bats.empty() && colony.bats.size() <= RT64::Wr64BatLimit, "bats", int(colony.bats.size()));
    for (uint32_t i = 0; i < colony.bats.size(); ++i) {
        const auto& bat = colony.bats[i];
        const auto& flight = colony.flights[bat.flight];
        const Point roost = course.roosts[i];
        check(roost[1] > 300 && roost[1] < 460 && within(roost, course.outer) && !within(roost, course.inner), "a place to hang", int(i));
        Point last = RT64::wr64BatPlace(flight, bat, i, roost, 0.001f);
        check(std::hypot(last[0] - roost[0], last[1] - roost[1], last[2] - roost[2]) < 60, "takes off from where it hangs", int(i));
        for (float t = 0.05f; t < 9; t += 0.05f) {
            const Point p = RT64::wr64BatPlace(flight, bat, i, roost, t);
            check(std::hypot(p[0] - last[0], p[1] - last[1], p[2] - last[2]) < 130, "flies without a leap", int(i * 1000 + t * 20));
            check(p[1] > 90, "stays above the water", int(i));
            if (bat.along + 1080 * t < flight.open - 400) check(p[1] < 400, "stays below the roof", int(i));
            last = p;
        }
        for (uint32_t corner = 0; corner < RT64::Wr64BatCorners; ++corner) for (float t : {-1.0f, 0.0f, 0.2f, 3.0f, 9.5f}) {
            const Point p = RT64::wr64BatCorner(colony, RT64::wr64BatFlag(i, corner), roost, t), at = t > 0 ? RT64::wr64BatPlace(flight, bat, i, roost, t) : roost;
            check(std::isfinite(p[0] + p[1] + p[2]) && std::hypot(p[0] - at[0], p[1] - at[1], p[2] - at[2]) < 110, "size of a bat", int(i));
        }
    }
    {
        RT64::Wr64Bats bats;
        bats.set(std::make_shared<const RT64::Wr64Colony>(colony));
        bats.tick(10.0); bats.approach(3, 2000); bats.tick(10.1);
        check(bats.flown(3, 10.1) < 0, "hangs while nobody is near");
        bats.approach(3, 500); bats.tick(10.2);
        check(bats.flown(3, 12.0) > 0.5f && bats.flown(4, 12.0) < 0, "takes off when startled");
        bats.approach(3, 5000); check(bats.flown(3, 12.0) > 0, "stays in the air");
        bats.tick(25.0); bats.approach(3, 500); check(bats.flown(3, 25.0) > 0, "comes back unseen only");
        bats.approach(3, 5000); check(bats.flown(3, 25.0) < 0, "hangs again for the next lap");
    }
    size_t quads = 0;
    for (const auto* groves : {&course.rock, &course.lava}) for (const Grove& grove : *groves) quads += grove.quads.size();
    check(quads > 1000 && quads < 13000, "number of quads", int(quads));
    check(course.lamps.size() >= 10, "lava shines");
    check(!course.late[0].empty() && course.late[1].size() > course.late[0].size() && !course.lateLamps[0].empty(), "more lava each lap");
    check(course.steams.size() == 5 + course.late[0].size() + course.late[1].size(), "steam where each stream reaches the water");
    for (const auto& steam : course.steams) for (const Point& at : {steam.high, steam.low}) {
        float nearest = 1e9f;
        for (const Point& p : course.middle) nearest = std::min(nearest, std::hypot(p[0] - at[0], p[2] - at[2]));
        check(nearest > 250 && nearest < 1500, "steam stands at the shore, not on the way", int(nearest));
    }
    check(wr64::crater::quake(0).high == 0 && wr64::crater::quake(1).high < wr64::crater::quake(2).high && wr64::crater::quake(2).every < wr64::crater::quake(1).every, "quakes grow");
    for (float t = 0; t < 8; t += 0.05f) for (float away = 2600; away < 6900; away += 32) {
        const float high = wr64::crater::quake(2).high, wave = wr64::crater::quake_wave(away, t, high), next = wr64::crater::quake_wave(away + 32, t, high), later = wr64::crater::quake_wave(away, t + 0.05f, high);
        check(wave <= high && wave > -0.4f * high, "height of the wave", int(wave));
        check(std::abs(next - wave) / 32 < 0.30f && std::abs(later - wave) < 14, "a wave to ride, not a wall", int(away));
        if (away < 6000 && wave > 0.95f * high) check(t < 6, "is through before the next", int(t));
    }
    std::printf("%zu walls, %zu buoys, %zu quads, %zu lamps\n", course.walls.size(), course.buoys.size(), quads, course.lamps.size());
    if (failures) return 1;
    std::puts("crater: ok");
}
