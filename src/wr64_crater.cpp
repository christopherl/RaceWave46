#include "wr64_crater.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace wr64::crater {
namespace {
using scenery_geometry::Quad;
constexpr float Pi = 3.14159265f;
constexpr Point Peak = {0, 0, 300}; // The middle of the volcano.

Point operator+(Point a, Point b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Point operator-(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point operator*(Point a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(Point a, Point b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Point unit(Point a) { const float l = std::sqrt(dot(a, a)); return l > 1e-5f ? a * (1.0f / l) : Point{0, 1, 0}; }
Point mix(Point a, Point b, float s) { return a + (b - a) * s; }
// Always the same for the same pair of numbers, from -1 to 1.
float jitter(int a, int b) {
    uint32_t h = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 32767.5f - 1.0f;
}

struct Knot { float x, z, half; };
// The start lies where the host has it and leads the same way.
constexpr std::array Knots = {
    Knot{4300, 2000, 640}, Knot{4300, -200, 620}, Knot{4780, -2350, 580}, Knot{4050, -4250, 560}, Knot{1900, -4750, 420}, Knot{0, -4500, 360},
    Knot{-1900, -4000, 480}, Knot{-3700, -4000, 600}, Knot{-4900, -2600, 640}, Knot{-4400, -500, 900}, Knot{-4900, 1700, 740}, Knot{-4950, 4150, 580},
    Knot{-3150, 5620, 520}, Knot{-900, 5100, 380}, Knot{1200, 4700, 380}, Knot{3200, 4700, 560}, Knot{4350, 3600, 620},
};
constexpr int Steps = 7, Around = int(Knots.size()) * Steps;
constexpr int wrap(int i) { return ((i % Around) + Around) % Around; }
struct Span { int first, last; };
constexpr std::array Caves = {Span{30, 39}, Span{91, 101}};
bool roofed(int i) { return std::any_of(Caves.begin(), Caves.end(), [&](Span c) { return i >= c.first && i <= c.last; }); }
constexpr std::array Streams = {10, 47, 60, 76, 108}; // Where lava reaches the water.
// More of it with the second lap and with the third, also out of the outer wall.
struct Late { int at, lap; bool inside; };
constexpr std::array Lates = {Late{3, 1, true}, Late{54, 1, true}, Late{115, 1, true}, Late{15, 1, false}, Late{67, 1, false},
    Late{43, 2, true}, Late{65, 2, true}, Late{104, 2, true}, Late{26, 2, true}, Late{50, 2, false}, Late{86, 2, false}, Late{110, 2, false}};
// Zero from the start, above zero from a later lap on, below zero never.
int molten(int i, bool inside = true) {
    if (inside && std::find(Streams.begin(), Streams.end(), i) != Streams.end()) return 0;
    const auto late = std::find_if(Lates.begin(), Lates.end(), [&](const Late& l) { return l.at == i && l.inside == inside; });
    return late == Lates.end() ? -1 : late->lap;
}

// Between the third bend and the ramp the lagoon is wide, and rocks stand in it.
// Where along the lap, in steps, how far toward the volcano, and how wide.
struct Pillar { float at, across, wide; };
constexpr std::array Pillars = {Pillar{57.2f, -330, 84}, Pillar{57.6f, 270, 92}, Pillar{59.5f, -30, 96}, Pillar{59.9f, 590, 80}, Pillar{59.2f, -640, 88},
    Pillar{61.8f, -470, 92}, Pillar{62.8f, 500, 84}, Pillar{63.8f, -210, 78}, Pillar{66.0f, -80, 94}, Pillar{66.5f, -610, 84}, Pillar{66.4f, 530, 88}, Pillar{68.4f, -280, 84}};
// How the unseen marks lead between them.
struct Lead { int at; float across; };
constexpr std::array Leads = {Lead{57, -20}, Lead{59, -250}, Lead{61, -170}, Lead{62, -110}, Lead{66, 280}, Lead{68, 60}};
struct Loose { int at, lap, ahead; }; // Seen from there on, not behind a bend.
constexpr std::array Looses = {Loose{49, 0, 15}, Loose{77, 1, 13}, Loose{110, 1, 15}, Loose{6, 2, 16}};

// The way back to the lap opens around the step called exit.
struct Cut { int first, last, bar, exit; float deep, wide; bool gate; };
constexpr std::array Cuts = {Cut{8, 30, 19, 18, 250, 500, false}, Cut{72, 90, 81, 80, 200, 520, true}};
constexpr int RampOn = 4; // At which point of the second way.
constexpr float Roof = 760.0f, Arch = 330.0f, Foot = -200.0f, Shore = 60.0f;
struct Level { float away, high; };
constexpr std::array Slope = {Level{0, Foot}, Level{0, Shore}, Level{0.03f, 160}, Level{0.12f, 250}, Level{0.30f, 460}, Level{0.50f, 950}, Level{0.70f, 1750}, Level{0.88f, 2500}};
constexpr std::array Rim = {Level{0, Foot}, Level{0, Shore}, Level{0.02f, 300}, Level{0.06f, 640}, Level{0.13f, 1000}, Level{0.22f, 1350}, Level{0.32f, 1200}};

// Hills and dips along the lap: broad ones, smaller ones on them. At, in steps
// of the lap, may lie between two; the lap closes.
float ridge(float at, int seed) {
    float sum = 0, weight = 0.62f;
    for (int wide : {7, 3, 1}) { // Steps to a hill. The last ones close the lap unevenly, unseen.
        const int hills = Around / wide;
        const float s = at / float(Around) * float(hills), base = std::floor(s), f = s - base, t = f * f * (3 - 2 * f);
        const int a = (int(base) % hills + hills) % hills, b = (a + 1) % hills;
        sum += weight * (jitter(a, seed + wide) * (1 - t) + jitter(b, seed + wide) * t);
        weight *= 0.42f;
    }
    return sum;
}

Point level(const Point& shore, Level l, int i, int row, bool inside) {
    const bool cave = roofed(i);
    Point p = inside ? mix(shore, Peak, l.away) : shore + (shore - Peak) * l.away;
    p[1] = l.high;
    if (row == 1 && !cave) p[1] = 62.0f + 46.0f * jitter(i, inside ? 41 : 42); // No quay: the edge rises and falls.
    if (row >= 2) {
        // Low down it is rough; the skyline above has no teeth.
        const bool crest = row >= 4;
        const float rough = 1.0f + (crest ? 0.34f * ridge(float(i), inside ? 2000 : 2100) + 0.03f * jitter(i, row * 7) : 0.16f * jitter(i, row * 7 + (inside ? 3 : 0)));
        p[1] *= rough;
        if (row < int(inside ? Slope.size() : Rim.size()) - 1) { p[0] += 34.0f * jitter(i, row + 40); p[2] += 34.0f * jitter(i, row + 80); }
        if (cave) p[1] = std::max(p[1], Roof + 60.0f * jitter(i, row + 9) + 60.0f * float(row - 2));
    }
    return p;
}

struct Painter {
    std::vector<Lamp> lamps;
    std::array<uint8_t, 3> shade(Point at, Point normal) const {
        const float sun = std::max(dot(normal, unit({0.35f, 0.75f, 0.30f})), 0.0f), high = std::clamp(at[1] / 1500.0f, 0.0f, 1.0f);
        const Point stone = mix(Point{0.52f, 0.53f, 0.57f}, Point{0.62f, 0.61f, 0.62f}, high);
        Point color = stone * (0.45f + 0.70f * sun);
        for (const Lamp& lamp : lamps) {
            const Point way = lamp.at - at;
            const float near_ = 1.0f / (1.0f + dot(way, way) / (300.0f * 300.0f));
            color = color + lamp.color * (1.1f * near_ * near_);
        }
        std::array<uint8_t, 3> out{};
        for (size_t i = 0; i < 3; ++i) out[i] = uint8_t(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));
        return out;
    }
    // Corners go around; the first two lie along the shore, from texel u0 to u1.
    void stone(std::vector<Quad>& out, const std::array<Point, 4>& p, float u0, float u1, float v0, float v1, float dim = 1.0f) const {
        Point n = unit(cross(p[1] - p[0], p[3] - p[0]));
        if (n[1] < 0.0f) n = n * -1.0f;
        const float base = std::floor(u0 / 64.0f) * 64.0f;
        Quad quad;
        for (size_t i = 0; i < 4; ++i) {
            for (size_t k = 0; k < 3; ++k) quad[i].position[k] = int16_t(std::lround(p[i][k]));
            quad[i].texcoord = {int16_t(std::lround(((i == 0 || i == 3 ? u0 : u1) - base) * 32.0f)), int16_t(std::lround((i < 2 ? v0 : v1) * 32.0f))};
            quad[i].color = shade(p[i], n);
            for (uint8_t& c : quad[i].color) c = uint8_t(std::min(float(c) * dim, 255.0f));
        }
        out.push_back(quad);
    }
    // Lava: along is where in its picture, across from one glowing rim to the other.
    static void flow(std::vector<Quad>& out, const std::array<Point, 4>& p, const std::array<float, 4>& along, const std::array<float, 4>& across, const std::array<float, 4>& heat) {
        Quad quad;
        const float base = std::floor(*std::min_element(along.begin(), along.end()) / 64.0f) * 64.0f;
        for (size_t i = 0; i < 4; ++i) {
            for (size_t k = 0; k < 3; ++k) quad[i].position[k] = int16_t(std::lround(p[i][k]));
            quad[i].texcoord = {int16_t(std::lround((along[i] - base) * 32.0f)), int16_t(std::lround(across[i] * 1024.0f))};
            const float h = std::clamp(heat[i], 0.0f, 1.0f);
            quad[i].color = {255, uint8_t(std::lround(150 + 105 * h)), uint8_t(std::lround(120 + 135 * h))};
            // Under water it freezes and goes out.
            quad[i].fade = uint8_t(std::lround(255.0f * std::clamp((p[i][1] + 185.0f) / 85.0f, 0.0f, 1.0f)));
        }
        out.push_back(quad);
    }
};

// A crack with lava in it, hot along its middle: jagged, thin at both ends
// unless it goes on. Across says which way it is wide.
void fissure(std::vector<Quad>& out, Point a, Point b, Point across, float w0, float w1, bool ends, int seed, float* run = nullptr) {
    constexpr int Parts = 6;
    constexpr float Rim = 1.9f; // The glow on the rock reaches beyond the crack.
    std::array<Point, Parts + 1> middle; std::array<float, Parts + 1> wide, along;
    const float swing = std::min(std::sqrt(dot(b - a, b - a)) * 0.09f, 34.0f);
    // A stream has one scale all the way; a crack its own, drawn out a little.
    const float texels = run ? 0.15f : 16.0f / (std::max(w0, w1) * Rim) * 0.7f;
    float at = run ? *run : 64.0f * float(seed % 7) + 9.0f * float(seed % 13);
    for (int k = 0; k <= Parts; ++k) {
        const float s = float(k) / Parts;
        const bool tip = k == 0 || k == Parts;
        middle[size_t(k)] = mix(a, b, s) + across * (tip ? 0.0f : swing * jitter(seed, k + 1100));
        wide[size_t(k)] = Rim * (w0 + (w1 - w0) * s) * (tip ? (ends ? 0.12f : 1.0f) : 1.0f + (run ? 0.18f : 0.45f) * jitter(seed, k + 1120));
        // The picture moves toward its end: down a stream, which is built upward.
        if (k) { const Point step = middle[size_t(k)] - middle[size_t(k) - 1]; at += std::sqrt(dot(step, step)) * texels * (run ? -1.0f : 1.0f); }
        along[size_t(k)] = at;
    }
    if (run) *run = at;
    for (int k = 0; k < Parts; ++k) {
        const size_t i = size_t(k), j = i + 1;
        const float h0 = 0.8f + 0.2f * jitter(seed, k + 1140), h1 = 0.8f + 0.2f * jitter(seed, k + 1141);
        for (float side : {-1.0f, 1.0f})
            Painter::flow(out, {middle[i] + across * (side * wide[i]), middle[i], middle[j], middle[j] + across * (side * wide[j])},
                {along[i], along[i], along[j], along[j]}, {0.5f + 0.5f * side, 0.5f, 0.5f, 0.5f + 0.5f * side}, {h0, h0, h1, h1});
    }
}

// A lump of cold lava: a round body with dents, sunk into the ground.
void boulder(const Painter& paint, std::vector<Quad>& out, Point foot, float size, int seed) {
    constexpr int Sides = 6, Rings = 3;
    std::array<std::array<Point, Sides>, Rings + 1> body;
    for (int r = 0; r <= Rings; ++r) for (int s = 0; s < Sides; ++s) {
        const float up = float(r) / float(Rings) * 0.5f * Pi, angle = 2 * Pi * (float(s) + 0.4f * float(r & 1)) / Sides + float(seed);
        const float far = size * (r == Rings ? 0.2f : std::cos(up * 0.8f)) * (1.0f + 0.24f * jitter(seed + s, r + 900));
        body[size_t(r)][size_t(s)] = foot + Point{std::cos(angle) * far * (1.0f + 0.2f * jitter(seed, 950)), size * (0.72f * std::sin(up) * (1.0f + 0.2f * jitter(seed + s, r + 920)) - 0.25f), std::sin(angle) * far};
    }
    for (int r = 0; r < Rings; ++r) for (int s = 0; s < Sides; ++s) {
        const size_t t = size_t((s + 1) % Sides);
        paint.stone(out, {body[size_t(r)][size_t(s)], body[size_t(r)][t], body[size_t(r) + 1][t], body[size_t(r) + 1][size_t(s)]}, 11.0f * float(s), 11.0f * float(s + 1), 9.0f * float(r), 9.0f * float(r + 1), 1.15f);
    }
    paint.stone(out, {body[Rings][0], body[Rings][1], body[Rings][2], body[Rings][3]}, 0, 6, 0, 6, 1.25f);
    paint.stone(out, {body[Rings][3], body[Rings][4], body[Rings][5], body[Rings][0]}, 0, 6, 0, 6, 1.25f);
}

// Columns of basalt in the water, one in the middle and six around it, broken
// off at different heights; lava shows in the one toward who comes.
void pillar(const Painter& paint, std::vector<Quad>& out, std::vector<Quad>& glow, const Point& at, float wide, const Point& toward, int seed) {
    const float ahead = std::atan2(toward[2], toward[0]), size = 0.36f * wide, inner = size * 0.866f;
    const Point lean{0.10f * jitter(seed, 4001), 0, 0.10f * jitter(seed, 4002)};
    const auto raise = [&](Point p, float up) { p = p + lean * up; p[1] = up; return p; };
    for (int c = 0; c < 7; ++c) {
        const float angle = ahead + float(c - 1) * Pi / 3;
        const Point core = c ? at + Point{std::cos(angle), 0, std::sin(angle)} * (inner * 2.0f) : at;
        const float top = wide * (c == 0 ? 2.7f + 0.4f * jitter(seed, 4005) : c == 1 ? 1.65f + 0.25f * jitter(seed, 4006) : 1.45f + 0.85f * jitter(seed * 7 + c, 4007));
        const float slant = ahead + Pi * jitter(seed * 7 + c, 4008), tilt = 0.30f + 0.2f * jitter(seed * 7 + c, 4009);
        const auto corner = [&](int side, int row) {
            const float a = ahead + (float(side % 6) + 0.5f) * Pi / 3, thin = row < 2 ? 1.0f : row == 2 ? 0.97f : 0.90f;
            const Point p = core + Point{std::cos(a), 0, std::sin(a)} * (size * thin);
            const float up = row == 0 ? Foot : row == 1 ? 0.0f : row == 2 ? 0.55f * top : top + tilt * size * std::cos(a - slant) * 1.3f;
            return raise(p, up);
        };
        const float u = 9.0f * float(c + seed);
        for (int side = 0; side < 6; ++side) for (int row = 0; row < 3; ++row) {
            const float v0 = corner(side, row)[1] / 5.0f, v1 = corner(side, row + 1)[1] / 5.0f;
                paint.stone(out, {corner(side, row), corner(side + 1, row), corner(side + 1, row + 1), corner(side, row + 1)}, u + 7.0f * float(side), u + 7.0f * float(side + 1), v0, v1, 1.15f + 0.3f * jitter(seed * 7 + c, side + 4030));
        }
        for (int half : {0, 3}) paint.stone(out, {corner(half, 3), corner(half + 1, 3), corner(half + 2, 3), corner(half + 3, 3)}, u, u + 9.0f, 0, 9.0f, 1.5f);
        if (c == 1) {
            const Point face = core + toward * (inner + 3.0f), left = {toward[2], 0, -toward[0]};
            const float sway = size * 0.22f * jitter(seed, 4200);
            fissure(glow, raise(face + left * sway, top * 0.80f), raise(face - left * sway, -14.0f), left, 4.0f, 8.0f, true, seed + 8000);
        }
    }
}

// A whole boulder around its middle.
void lump(const Painter& paint, std::vector<Quad>& out, std::vector<Quad>& glow, float size, int seed) {
    constexpr int Sides = 8, Rings = 6;
    const auto body = [&](int ring, int side) {
        const int s = side % Sides;
        const bool pole = ring == 0 || ring == Rings;
        const float up = (float(ring) / Rings - 0.5f) * Pi, angle = 2 * Pi * float(s) / Sides, far = size * (1.0f + (pole ? 0.0f : 0.17f) * jitter(seed + s, ring + 4100));
        return Point{std::cos(angle) * std::cos(up) * far, std::sin(up) * far * 0.92f, std::sin(angle) * std::cos(up) * far};
    };
    for (int r = 0; r < Rings; ++r) for (int s = 0; s < Sides; ++s)
        paint.stone(out, {body(r, s), body(r, s + 1), body(r + 1, s + 1), body(r + 1, s)}, 10.0f * float(s), 10.0f * float(s + 1), 11.0f * float(r), 11.0f * float(r + 1), 1.3f);
    for (int s : {0, 2, 5}) for (int r = 1; r + 1 < Rings; ++r) { // Still hot: cracks along its edges, seen from afar.
        const Point a = body(r, s) * 1.02f, b = body(r + 1, s) * 1.02f, out_ = unit(a + b);
        fissure(glow, a, b, unit(cross(b - a, out_)), size * 0.055f, size * 0.055f, true, seed * 40 + s * 8 + r);
    }
}

// A stretch between two points of the shore, open toward the water.
Wall shore_wall(Point a, Point b, Point water) {
    Point way = unit(b - a), n = {-way[2], 0, way[0]};
    if (dot(n, water - mix(a, b, 0.5f)) < 0.0f) n = n * -1.0f;
    const Point t = {n[2], 0, -n[0]}; // As the game has it.
    if (dot(t, b - a) < 0.0f) std::swap(a, b);
    constexpr float Over = 18.0f; // Neighbors overlap, so that no corner is open.
    const Point from = a - t * Over;
    return {{from[0], from[2], n[0], n[2], t[0], t[2], std::hypot(b[0] - a[0], b[2] - a[2]) + 2 * Over, 0}};
}

}

float quake_wave(float away, float seconds, float high) {
    if (high <= 0.0f || seconds <= 0.0f || seconds >= QuakeLasts) return 0.0f;
    const float behind = away - (QuakeFrom + QuakeSpeed * seconds); // Less than zero after it has passed.
    const float size = high * std::min(seconds / 0.6f, 1.0f) * std::min((QuakeLasts - seconds) / 1.2f, 1.0f);
    const auto hump = [](float x, float wide) { return std::exp(-x * x / (wide * wide)); };
    return size * (hump(behind, 250.0f) - 0.28f * hump(behind + 480.0f, 300.0f) + 0.32f * hump(behind + 900.0f, 260.0f));
}

Point fall_place(const Point& from, const Point& to, bool stays, float seconds, float water) {
    if (seconds <= 0.0f) return from;
    if (seconds < FallShakes) return from + Point{7.0f * std::sin(seconds * 47.0f), 5.0f * std::abs(std::sin(seconds * 39.0f)), 7.0f * std::cos(seconds * 53.0f)} * (seconds / FallShakes);
    if (seconds < FallHits) {
        const float s = (seconds - FallShakes) / FallLasts;
        Point p = mix(from, to, s);
        p[1] = from[1] + (water - from[1]) * s * s + 90.0f * s * (1 - s);
        return p;
    }
    Point p = to;
    const float after = seconds - FallHits, end = stays ? LargeRests : Buried;
    p[1] = std::max(water - (stays ? 260.0f : 330.0f) * after, std::min(end, water));
    return p;
}

float fall_wave(float away, float seconds, float high) {
    if (high <= 0.0f || seconds <= 0.0f || seconds >= 5.0f || away >= FallReach) return 0.0f;
    const auto hump = [](float x, float wide) { return std::exp(-x * x / (wide * wide)); };
    const float front = away - 520.0f * seconds - 60.0f;
    const float size = high * std::min(seconds / 0.45f, 1.0f) * std::min((5.0f - seconds) / 1.5f, 1.0f) * std::min((FallReach - away) / 800.0f, 1.0f);
    return size * (hump(front, 265.0f) - 0.32f * hump(front + 490.0f, 270.0f) + 0.45f * hump(front + 920.0f, 265.0f));
}

double surge_rate(double seconds, float along, float pace, float bar) {
    const float left = bar - along;
    if (left < SurgeSettles || pace < 300.0f) return 1.0;
    const double arrives = left / pace;
    // Its crest is then a little ahead of the bar, and the rider on its back.
    double takes = std::remainder((bar + 30.0) / SurgeSpeed - seconds, double(SurgeEvery));
    takes += std::round((arrives - takes) / SurgeEvery) * SurgeEvery;
    // Done by the time it settles, then at its own pace.
    const double settles = SurgeSettles / pace, before = std::max(arrives - settles, 0.05);
    return std::clamp((takes - settles) / before, 0.35, 2.4);
}

float surge(float along, float bar, double seconds, int32_t laps) {
    if (along < -200.0f || along > bar + 500.0f) return 0.0f;
    // It rises on its way in and breaks behind the bar.
    const float in = std::clamp((along + 200.0f) / (bar + 60.0f), 0.0f, 1.0f), out = std::clamp((along - bar - 60.0f) / 420.0f, 0.0f, 1.0f);
    const float size = surge_crest(laps) * in * in * (3 - 2 * in) * (1 - out * out * (3 - 2 * out));
    const double every = double(SurgeEvery) * SurgeSpeed;
    float away = float(std::fmod(double(along) - seconds * SurgeSpeed, every)); // From the crest behind, ahead being more.
    if (away < 0) away += float(every);
    const float back = float(every) - away, front = away; // To the crest ahead and past the one behind.
    return size * std::max(std::exp(-front * front / (120.0f * 120.0f)), std::exp(-back * back / (270.0f * 270.0f)));
}

std::array<Wall, 2> ramp_sides(const std::array<Point, 4>& ramp, float water) {
    const Point core = (ramp[0] + ramp[1] + ramp[2] + ramp[3]) * 0.25f;
    const auto side = [&](Point foot, Point top) {
        const Point low = mix(foot, top, std::clamp((water + 20.0f - foot[1]) / (top[1] - foot[1]), 0.0f, 0.9f)), half = mix(low, top, 0.5f);
        return shore_wall({low[0], 0, low[2]}, {top[0], 0, top[2]}, half + (half - core) * 9.0f);
    };
    return {side(ramp[0], ramp[3]), side(ramp[1], ramp[2])};
}

namespace {
Face ride(Point a, Point b, Point c) {
    Point n = unit(cross(b - a, c - a));
    if (n[1] < 0) n = n * -1.0f;
    const auto outward = [&](Point p, Point q, Point other) {
        const Point e = unit(cross(q - p, n));
        return dot(e, other - p) > 0.0f ? e * -1.0f : e;
    };
    const Point ab = outward(a, b, c), ac = outward(a, c, b), bc = outward(b, c, a);
    return {{a[0], a[1], a[2], n[0], n[1], n[2], ab[0], ab[1], ab[2], ac[0], ac[1], ac[2], bc[0], bc[1], bc[2], dot(a - b, bc)}};
}

constexpr int32_t Low = -8192, Size = 16384, Cell = 256, Cells = Size / Cell;
// Calls add(cell) for each square within reach of a box.
template<class F> void cover(float x0, float z0, float x1, float z1, F&& add) {
    constexpr float Reach = 48.0f;
    const auto cell = [](float v) { return std::clamp(int(std::floor((v - float(Low)) / float(Cell))), 0, Cells - 1); };
    for (int z = cell(std::min(z0, z1) - Reach); z <= cell(std::max(z0, z1) + Reach); ++z)
        for (int x = cell(std::min(x0, x1) - Reach); x <= cell(std::max(x0, x1) + Reach); ++x) add(size_t(z * Cells + x));
}
}

Course build() {
    Course course;
    std::vector<float> run; // Distance along the lap.
    std::vector<Point> aside;
    for (int i = 0; i < Around; ++i) {
        const int k = i / Steps, n = int(Knots.size());
        const float t = float(i % Steps) / float(Steps);
        const auto at = [&](auto member) {
            const float a = Knots[size_t((k + n - 1) % n)].*member, b = Knots[size_t(k)].*member, c = Knots[size_t((k + 1) % n)].*member, d = Knots[size_t((k + 2) % n)].*member;
            const float value = 0.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
            const float slope = 0.5f * ((c - a) + 2 * (2 * a - 5 * b + 4 * c - d) * t + 3 * (3 * b - a - 3 * c + d) * t * t);
            return std::array<float, 2>{value, slope};
        };
        const auto x = at(&Knot::x), z = at(&Knot::z), half = at(&Knot::half);
        const Point way = unit({x[1], 0, z[1]}), left = {way[2], 0, -way[0]};
        const float rough = roofed(i) ? 18.0f : 55.0f;
        course.middle.push_back({x[0], 0, z[0]});
        aside.push_back(left);
        course.inner.push_back(course.middle.back() + left * (half[0] + rough * jitter(i, 1)));
        course.outer.push_back(course.middle.back() - left * (half[0] + rough * jitter(i, 2)));
        run.push_back(i ? run.back() + std::hypot(x[0] - course.middle[size_t(i) - 1][0], z[0] - course.middle[size_t(i) - 1][2]) : 0.0f);
    }
    // The outer shore turns at every second step only: walls are few.
    for (int i = 1; i + 1 < Around; i += 2) course.outer[size_t(i)] = mix(course.outer[size_t(i) - 1], course.outer[size_t(i) + 1], 0.5f);
    // So does the inner one where no way leaves it.
    const auto coarse = [](int i) { return i % 2 == 0 && i > 0 && i + 2 < Around && std::none_of(Cuts.begin(), Cuts.end(), [&](const Cut& c) { return i + 2 >= c.first && i <= c.last; }); };
    for (int i = 0; i + 2 < Around; ++i) if (coarse(i)) course.inner[size_t(i) + 1] = mix(course.inner[size_t(i)], course.inner[size_t(i) + 2], 0.5f);
    course.shore = course.inner;
    struct Island { std::vector<Point> front, back; int first; bool cutHead = false, cutTail = false; };
    std::vector<Island> islands;
    for (const Cut& cut : Cuts) {
        const auto ease = [](float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return x * x * (3 - 2 * x); };
        const Point from = course.inner[size_t(cut.first)], to = course.inner[size_t(cut.last)];
        Point out = {-(to - from)[2], 0, (to - from)[0]};
        out = unit(out);
        if (dot(out, from - Peak) < 0) out = out * -1.0f;
        for (int i = cut.first + 2; i < cut.last - 1; i += 2) course.inner[size_t(i)] = mix(course.inner[size_t(i) - 1], course.inner[size_t(i) + 1], 0.5f);
        Channel channel; channel.first = cut.first; channel.last = cut.last; channel.wide = cut.wide; channel.gate = cut.gate;
        Island island; island.first = 0;
        for (int i = cut.first; i <= cut.last; ++i) {
            const float t = float(i - cut.first) / float(cut.last - cut.first), end = std::min(t, 1 - t);
            const Point old = course.inner[size_t(i)];
            // An even bow, so that nothing juts into the way.
            Point p = mix(from, to, t) - out * (cut.deep * std::sin(t * Pi) * std::sin(t * Pi));
            p = p + Point{14 * jitter(i, 60), 0, 14 * jitter(i, 61)} * ease(0, 0.2f, end);
            course.shore[size_t(i)] = p;
            const Point across = p + out * cut.wide;
            channel.way.push_back(p + out * (0.5f * cut.wide));
            channel.run.push_back(channel.run.empty() ? 0.0f : channel.run.back() + std::hypot(channel.way.back()[0] - channel.way[channel.way.size() - 2][0], channel.way.back()[2] - channel.way[channel.way.size() - 2][2]));
            if (dot(old - across, out) > 130.0f) {
                if (island.front.empty()) island.first = i;
                island.front.push_back(old); island.back.push_back(across);
            }
        }
        channel.bar = cut.bar - cut.first;
        // Pointed at both ends.
        const Point head = mix(island.front.front(), island.back.front(), 0.5f), tail = mix(island.front.back(), island.back.back(), 0.5f);
        const Point before = head - unit(island.front[1] + island.back[1] - head * 2) * 130.0f, behind = tail + unit(tail * 2 - island.front[island.front.size() - 2] - island.back[island.back.size() - 2]) * 130.0f;
        for (auto* line : {&island.front, &island.back}) { line->insert(line->begin(), before); line->push_back(behind); }
        // Two of them, with the way back to the lap between.
        {
            const size_t gone = size_t(cut.exit - island.first + 1);
            const auto between = [&](const std::vector<Point>& line, float at) { return mix(line[gone + size_t(at < 0 ? -1 : 0)], line[gone + size_t(at < 0 ? 0 : 1)], at < 0 ? 1 + at : at); };
            channel.exit = {between(island.back, -0.9f), between(island.front, -0.75f), between(island.back, 0.5f), between(island.front, 0.5f)};
            Island rest; rest.first = cut.exit + 1; rest.cutHead = island.cutTail = true;
            rest.front.assign(island.front.begin() + ptrdiff_t(gone), island.front.end()); rest.back.assign(island.back.begin() + ptrdiff_t(gone), island.back.end());
            island.front.resize(gone + 1); island.back.resize(gone + 1);
            island.back.back() = channel.exit[0]; island.front.back() = channel.exit[1];
            rest.back.front() = channel.exit[2]; rest.front.front() = channel.exit[3];
            course.inner[size_t(cut.exit)] = course.shore[size_t(cut.exit)];
            islands.push_back(island); islands.push_back(rest);
            course.channels.push_back(channel);
            island.front.resize(size_t(rest.first - island.first) + rest.front.size()); // As long as both.
        }
        // What the lap sees of the volcano beside the openings.
        for (int i = cut.first; i <= cut.last; ++i)
            if (i < island.first || i >= island.first + int(island.front.size()) - 2) course.inner[size_t(i)] = course.shore[size_t(i)];
    }
    const auto& middle = course.middle; const auto& inner = course.shore; const auto& outer = course.outer; // The shores of the land.
    const float lap = run.back() + std::hypot(middle[0][0] - middle.back()[0], middle[0][2] - middle.back()[2]);

    for (int i = 0; i < Around; ++i) {
        const size_t a = size_t(i), b = size_t(wrap(i + 1));
        const Point water = mix(middle[a], middle[b], 0.5f);
        if (coarse(i)) course.walls.push_back(shore_wall(inner[a], inner[a + 2], unit(outer[a] + outer[a + 2] - inner[a] - inner[a + 2]) * 60.0f + mix(inner[a], inner[a + 2], 0.5f)));
        else if (i == 0 || !coarse(i - 1)) course.walls.push_back(shore_wall(inner[a], inner[b], unit(outer[a] + outer[b] - inner[a] - inner[b]) * 60.0f + mix(inner[a], inner[b], 0.5f)));
        const bool straight = i % 2 == 0 && i + 2 < Around;
        if (straight || i + 1 == Around) course.walls.push_back(shore_wall(outer[a], outer[straight ? a + 2 : b], water));
    }
    for (const Island& island : islands) {
        for (size_t i = 0; i + 1 < island.front.size();) { // Every second point, as the shore of the lap.
            const size_t end = island.front.size() - 1, j = i == 0 ? 1 : i + 2 < end ? i + 2 : i + 1; // The tips on their own.
            const Point rock = mix(mix(island.front[i], island.front[j], 0.5f), mix(island.back[i], island.back[j], 0.5f), 0.5f);
            for (const auto* line : {&island.front, &island.back}) {
                const Point edge = mix((*line)[i], (*line)[j], 0.5f);
                course.walls.push_back(shore_wall((*line)[i], (*line)[j], edge + (edge - rock) * 4.0f));
            }
            i = j;
        }
        for (bool head : {true, false}) if (head ? island.cutHead : island.cutTail) {
            const Point a = head ? island.front.front() : island.front.back(), b = head ? island.back.front() : island.back.back();
            const Point rock = head ? mix(island.front[1], island.back[1], 0.5f) : mix(island.front[island.front.size() - 2], island.back[island.back.size() - 2], 0.5f), edge = mix(a, b, 0.5f);
            course.walls.push_back(shore_wall(a, b, edge + (edge - rock) * 4.0f));
        }
    }
    for (Channel& channel : course.channels) {
        const size_t k = size_t(channel.bar);
        const Point at = channel.way[k], way = unit(channel.way[k + 1] - channel.way[k - 1]), left = {way[2], 0, -way[0]};
        for (float side : {-1.0f, 1.0f}) {
            channel.barWalls[side < 0 ? 0 : 1] = course.walls.size();
            const Point line = at + way * (40.0f * side);
            course.walls.push_back(shore_wall(line - left * (0.56f * channel.wide), line + left * (0.56f * channel.wide), at + way * (400.0f * side)));
        }
    }

    // Four walls around a rock, one corner toward who comes.
    const auto around = [&](Point at, float wide, Point way) {
        const size_t first = course.walls.size();
        const Point left = {way[2], 0, -way[0]};
        const std::array<Point, 4> corner = {at + way * wide, at + left * wide, at - way * wide, at - left * wide};
        for (size_t k = 0; k < 4; ++k) {
            const Point a = corner[k], b = corner[(k + 1) % 4], edge = mix(a, b, 0.5f);
            course.walls.push_back(shore_wall(a, b, edge + (edge - at) * 4.0f));
        }
        return first;
    };
    for (const Pillar& p : Pillars) {
        const size_t i = size_t(p.at);
        const float t = p.at - float(i);
        Point at = mix(middle[i] + aside[i] * p.across, middle[i + 1] + aside[i + 1] * p.across, t);
        at[1] = 0;
        course.rocks.push_back({at, p.wide, around(at, p.wide * 1.25f, unit(middle[i + 1] - middle[i]))});
    }
    for (const Loose& loose : Looses) {
        const size_t i = size_t(loose.at);
        const Point shore = outer[i], in = unit(middle[i] - shore), way = unit(middle[i + 1] - middle[i]);
        Course::Fall fall;
        fall.at = loose.at; fall.lap = loose.lap; fall.ahead = loose.ahead;
        fall.from = shore - in * 230.0f; fall.from[1] = 640.0f;
        fall.large = shore + in * 130.0f; fall.small = shore + in * 330.0f + way * 210.0f;
        // Two walls slant out from the shore to its front: there is no corner behind it to get stuck in.
        const Point tip = shore + in * (130.0f + 1.12f * LargeSize);
        fall.wall = course.walls.size();
        for (float side : {-1.0f, 1.0f}) {
            const Point base = shore + way * (300.0f * side), end = base + unit(base - tip) * 70.0f; // On into the shore.
            course.walls.push_back(shore_wall(tip, end, mix(tip, base, 0.5f) + in * 400.0f + way * (400.0f * side)));
        }
        course.falls.push_back(fall);
    }

    // Lava lights the rock and the water beside it.
    Painter paint;
    for (int i : Streams) {
        const Point at = mix(inner[size_t(i)], inner[size_t(wrap(i + 1))], 0.5f), out = unit(middle[size_t(i)] - at);
        paint.lamps.push_back({at + Point{0, 90, 0} + out * 20.0f, {1.0f, 0.36f, 0.08f}, out});
    }
    const auto arch = [&](int i, float share) { // From the inner wall over the water to the outer one.
        const Point a = inner[size_t(i)], b = outer[size_t(i)];
        Point p = mix(a, b, 0.5f - 0.5f * std::cos(share * Pi));
        p[1] = Shore + Arch * std::sin(share * Pi);
        if (share > 0.01f && share < 0.99f) p[1] += 26.0f * jitter(i, int(share * 100.0f));
        return p;
    };
    struct Vein { Point a, b, wide; };
    std::vector<Vein> veins;
    for (Span cave : Caves) for (int i = cave.first + 1; i + 1 < cave.last; i += 2) for (float side : {0.10f, 0.90f}) {
        const bool other = (i / 2) & 1;
        const float low = side < 0.5f ? 0.06f : 0.94f, high = side < 0.5f ? 0.22f : 0.78f;
        const Point core = mix(middle[size_t(i)], middle[size_t(i + 1)], 0.5f) + Point{0, 120, 0};
        Point a = arch(i, other ? low : high), b = arch(i + 1, other ? high : low);
        a = a + unit(core - a) * 14.0f; b = b + unit(core - b) * 14.0f;
        veins.push_back({a, b, unit(cross(b - a, core - a))});
        const Point at = mix(a, b, 0.5f), out = unit({core[0] - at[0], 0, core[2] - at[2]});
        paint.lamps.push_back({at + out * 25.0f, {0.80f, 0.27f, 0.06f}, out});
    }
    course.lamps = paint.lamps;

    // Bats hang below the roofs in clusters, and leave along the cave.
    for (Span cave : Caves) {
        RT64::Wr64Flight flight;
        for (int i = cave.first; i <= cave.last + 14; ++i) {
            const Point& p = middle[size_t(wrap(i))];
            flight.run.push_back(flight.way.empty() ? 0.0f : flight.run.back() + std::hypot(p[0] - flight.way.back()[0], p[2] - flight.way.back()[1]));
            flight.way.push_back({p[0], p[2]});
        }
        flight.open = flight.run[size_t(cave.last - cave.first)];
        for (int k = 0; k < 28; ++k) {
            const int i = cave.first + 3 + 2 * (k % 3), seed = cave.first * 40 + k;
            const float s = 0.5f + 0.5f * jitter(seed, 2500), t = 0.5f + 0.48f * jitter(seed, 2501); // Along and across, between two ribs beside the top.
            const float rib = 3 + float(k / 3 % 2);
            const Point roof = mix(mix(arch(i, rib / 8), arch(i, (rib + 1) / 8), t), mix(arch(i + 1, rib / 8), arch(i + 1, (rib + 1) / 8), t), s);
            const size_t step = size_t(i - cave.first);
            const Point core = mix(middle[size_t(i)], middle[size_t(i + 1)], s), way = unit(middle[size_t(i + 1)] - middle[size_t(i)]);
            course.roosts.push_back(roof + Point{0, 2, 0});
            course.colony.bats.push_back({uint32_t(course.colony.flights.size()), flight.run[step] + (flight.run[step + 1] - flight.run[step]) * s, (roof[0] - core[0]) * way[2] - (roof[2] - core[2]) * way[0]});
        }
        course.colony.flights.push_back(std::move(flight));
    }

    constexpr float Texel = 7.0f; // Units to a texel.
    constexpr int Bundle = 6;     // Steps of the lap in one model.
    for (int first = 0; first < Around; first += Bundle) {
        Grove rock, lava;
        for (int i = first; i < std::min(first + Bundle, Around); ++i) {
            const int j = wrap(i + 1);
            const float u0 = run[size_t(i)] / Texel, u1 = (j ? run[size_t(j)] : lap) / Texel;
            const auto side = [&](const std::vector<Point>& shore, const auto& levels, bool inside) {
                float v = 0, down = 2048.0f;
                Grove stream;
                for (size_t row = 0; row + 1 < levels.size(); ++row) {
                    const Point a = level(shore[size_t(i)], levels[row], i, int(row), inside), b = level(shore[size_t(j)], levels[row], j, int(row), inside);
                    const Point c = level(shore[size_t(j)], levels[row + 1], j, int(row) + 1, inside), d = level(shore[size_t(i)], levels[row + 1], i, int(row) + 1, inside);
                    const float next = v + std::sqrt(dot(d - a, d - a)) / Texel;
                    // What stands against the sky gets crags between the steps of the lap.
                    const size_t last = levels.size() - 1;
                    const int Parts = row + 2 >= last ? 4 : 1;
                    if (Parts == 1) paint.stone(rock.quads, {a, b, c, d}, u0, u1, v, next);
                    else for (int k = 0; k < Parts; ++k) {
                        const auto crag = [&](Point from, Point to, int part, size_t at) {
                            const float s = float(part) / float(Parts);
                            Point p = mix(from, to, s);
                            if (part % Parts == 0 || at + 2 <= last) return p; // Meets its neighbors.
                            // Between two steps the ridge runs on in a curve, with notches in it.
                            const float smooth = ridge(float(i) + s, inside ? 2000 : 2100) - (ridge(float(i), inside ? 2000 : 2100) * (1 - s) + ridge(float(i + 1), inside ? 2000 : 2100) * s);
                            p[1] += p[1] * 0.34f * smooth + (inside ? 46.0f : 34.0f) * jitter(i * 8 + part, int(at) + 2300);
                            const Point away = unit({p[0] - Peak[0], 0, p[2] - Peak[2]});
                            return p + away * (38.0f * jitter(i * 8 + part, int(at) + 2400));
                        };
                        const float t0 = float(k) / float(Parts), t1 = float(k + 1) / float(Parts);
                        paint.stone(rock.quads, {crag(a, b, k, row), crag(a, b, k + 1, row), crag(d, c, k + 1, row + 1), crag(d, c, k, row + 1)}, u0 + (u1 - u0) * t0, u0 + (u1 - u0) * t1, v, next);
                    }
                    // Lava runs down a winding gully; elsewhere it shows in cracks.
                    Point out = unit(cross(b - a, d - a));
                    if (dot(out, middle[size_t(i)] + Point{0, 3000, 0} - a) < 0.0f) out = out * -1.0f;
                    const auto on = [&](float s, float t) { return mix(mix(a, b, s), mix(d, c, s), t) + out * 9.0f; };
                    if (const int lap = molten(i, inside); lap >= 0) {
                        if (!inside && row > 3) { v = next; continue; } // It bursts out below the ridge.
                        const auto bend = [&](size_t r) { return 0.5f + 0.22f * jitter(i, int(r) + (inside ? 200 : 260)); };
                        const auto wide = [&](size_t r) { return !inside && r == 4 ? 5.0f : r == 0 ? 74.0f : r == 1 ? 58.0f : r == 2 ? 40.0f : 26.0f; };
                        fissure(stream.quads, on(bend(row), 0), on(bend(row + 1), 1), unit(b - a), wide(row), wide(row + 1), false, i * 16 + int(row) + (inside ? 0 : 7000), &down);
                        if (row == 0) {
                            const auto meets = [&](float height) { const float t = std::clamp((height - a[1]) / (d[1] - a[1]), 0.0f, 1.0f); return on(bend(0) + (bend(1) - bend(0)) * t, t) + out * 40.0f; };
                            course.steams.push_back({meets(float(tide(0))), meets(float(tide(99))), lap});
                            const Lamp lamp{on(bend(0), 0.9f) + Point{0, 60, 0} + out * 20.0f, {1.0f, 0.36f, 0.08f}, out};
                            if (lap > 0) course.lateLamps[size_t(lap - 1)].push_back(lamp);
                        }
                    } else if (inside && row >= 1 && row <= 5 && jitter(i, int(row) + 500) > 0.05f) {
                        const float s = 0.5f + 0.4f * jitter(i, int(row) + 600), t = 0.30f + 0.2f * jitter(i, int(row) + 700), lean = 0.6f * jitter(i, int(row) + 800);
                        fissure(lava.quads, on(s, t), on(std::clamp(s + lean, 0.02f, 0.98f), t + 0.45f), unit(b - a), 7.0f, 5.0f, true, i * 16 + int(row));
                    }
                    v = next;
                }
                if (const int lap = molten(i, inside); lap == 0) lava.quads.insert(lava.quads.end(), stream.quads.begin(), stream.quads.end());
                else if (lap > 0) course.late[size_t(lap - 1)].push_back(std::move(stream));
            };
            side(inner, Slope, true);
            side(outer, Rim, false);
            // Boulders behind the edge; what reaches over it stays clear of the way.
            const bool cut = std::any_of(Cuts.begin(), Cuts.end(), [&](const Cut& c) { return i >= c.first && i <= c.last; });
            if (!cut && !roofed(i) && !roofed(j) && molten(i) < 0) for (int k = 0; k < 3; ++k) {
                const bool inside = true;
                if (jitter(i, k + 1000) < (inside ? -0.35f : 0.2f)) continue;
                const float along = 0.5f + 0.45f * jitter(i, k + 1010), back = 0.5f + 0.5f * jitter(i, k + 1020), size = 34.0f + 34.0f * (jitter(i, k + 1030) + 1.0f);
                const auto& shore = inside ? inner : outer;
                const size_t low = inside && k == 2 ? 2 : 1;
                const auto edge = [&](size_t row) {
                    return mix(level(shore[size_t(i)], inside ? Slope[row] : Rim[row], i, int(row), inside), level(shore[size_t(j)], inside ? Slope[row] : Rim[row], j, int(row), inside), along);
                };
                boulder(paint, rock.quads, mix(edge(low), edge(low + 1), (inside ? 0.85f : 0.15f) * back), size, i * 5 + k);
            }
            // Islands between the lap and a channel, and the bar across it.
            for (const Island& island : islands) for (size_t k = 0; k + 1 < island.front.size(); ++k) {
                if (island.first - 1 + int(k) != i) continue;
                const auto across = [&](size_t at, size_t row) {
                    const Point a = island.front[at], b = island.back[at];
                    const bool tip = (at == 0 && !island.cutHead) || (at + 1 == island.front.size() && !island.cutTail);
                    const float thick = std::sqrt(dot(b - a, b - a)), near_ = std::min(std::min(float(at) + (island.cutHead ? 1.6f : 0.0f), float(island.front.size() - 1 - at) + (island.cutTail ? 1.6f : 0.0f)) / 4.0f, 1.0f), high = tip ? 24.0f : std::min(130.0f + 0.42f * thick, 430.0f) * (0.15f + 0.85f * near_);
                    constexpr std::array<Level, 8> Rows = {Level{0, 0}, Level{0, 0}, Level{0.12f, 0.55f}, Level{0.36f, 0.92f}, Level{0.62f, 1.0f}, Level{0.86f, 0.62f}, Level{1, 0}, Level{1, 0}};
                    Point p = mix(a, b, Rows[row].away);
                    p[1] = row == 0 || row == 7 ? Foot : row == 1 || row == 6 ? (tip ? 30.0f : 58.0f + 34.0f * jitter(int(at), int(row) + 3000)) : 40.0f + high * Rows[row].high * (1 + 0.20f * jitter(int(at), int(row) + 3010));
                    if (row > 1 && row < 6 && !tip) { p[0] += 26 * jitter(int(at), int(row) + 3020); p[2] += 26 * jitter(int(at), int(row) + 3030); }
                    return p;
                };
                float v = 0;
                for (size_t row = 0; row < 7; ++row) {
                    const Point a = across(k, row), b = across(k + 1, row), c = across(k + 1, row + 1), d = across(k, row + 1);
                    const float next = v + std::max(std::sqrt(dot(c - b, c - b)), std::sqrt(dot(d - a, d - a))) / Texel;
                    paint.stone(rock.quads, {a, b, c, d}, u0, u1, v, next);
                    v = next;
                }
                // The faces beside the way back to the lap.
                for (bool head : {true, false}) if (head ? island.cutHead && k == 0 : island.cutTail && k + 2 == island.front.size()) {
                    const size_t end = head ? 0 : k + 1;
                    const Point rest = across(head ? 1 : k, 3);
                    float u = 0;
                    for (size_t row = 1; row < 6; ++row) {
                        Point p = across(end, row), q = across(end, row + 1);
                        const float next = u + std::hypot(q[0] - p[0], q[2] - p[2]) / Texel;
                        const auto low = [](Point point) { point[1] = Foot; return point; };
                        float from = u, to = next;
                        if (dot(cross(low(q) - low(p), p - low(p)), p - rest) < 0.0f) { std::swap(p, q); std::swap(from, to); }
                        paint.stone(rock.quads, {low(p), low(q), q, p}, from, to, 0, 40);
                        u = next;
                    }
                }
            }
            for (const Channel& channel : course.channels) {
                if (i != channel.first + channel.bar) continue;
                // Lava in the rock on both sides shows where the way back to the lap begins.
                for (size_t face : {size_t(0), size_t(2)}) for (int n = 0; n < 3; ++n) {
                    const Point a = channel.exit[face], b = channel.exit[face + 1], along = unit(b - a), other = channel.exit[2 - face];
                    Point out = {along[2], 0, -along[0]};
                    if (dot(out, other - a) < 0.0f) out = out * -1.0f;
                    const Point foot = a + along * (45.0f + 95.0f * float(n)) + out * 7.0f;
                    fissure(lava.quads, foot + along * (30.0f * jitter(n, 3260 + int(face))) + Point{0, 74, 0}, foot + Point{0, -6, 0}, along, 4.0f, 9.0f, true, n + int(face) * 8 + 6100 + i * 32);
                }
                const size_t k = size_t(channel.bar);
                const Point at = channel.way[k], way = unit(channel.way[k + 1] - channel.way[k - 1]), left = {way[2], 0, -way[0]};
                constexpr int Teeth = 10;
                if (channel.gate) { // An arch from bank to bank, and the lip that hangs from it into the water.
                    const auto stone = [&](int n, int row, bool lip) {
                        const float s = float(n) / Teeth * 2 - 1, deep = std::array{-1.0f, -1.0f, 1.0f, 1.0f, -1.0f}[size_t(row)] * (lip ? 52.0f : 96.0f) * (1 + 0.14f * jitter(n, row % 4 + (lip ? 3200 : 3210)));
                        Point p = at + left * (0.66f * channel.wide * s) + way * deep;
                        const bool high = row == 1 || row == 2;
                        p[1] = lip ? (high ? 128.0f : -14.0f + 9 * jitter(n, row % 4 + 3220)) : high ? 215.0f + 110.0f * std::sqrt(1 - 0.8f * s * s) + 26 * jitter(n, row + 3230) : 38.0f + 8 * jitter(n, row % 4 + 3240);
                        return p;
                    };
                    for (bool lip : {false, true}) for (int n = 0; n < Teeth; ++n) for (int row = 0; row < 4; ++row)
                    {
                        std::array<Point, 4> p = {stone(n, row, lip), stone(n + 1, row, lip), stone(n + 1, row + 1, lip), stone(n, row + 1, lip)};
                        const Point core = (stone(n, 0, lip) + stone(n, 2, lip) + stone(n + 1, 0, lip) + stone(n + 1, 2, lip)) * 0.25f, face = (p[0] + p[1] + p[2] + p[3]) * 0.25f;
                        const bool turned = dot(cross(p[1] - p[0], p[3] - p[0]), face - core) < 0.0f;
                        if (turned) { std::swap(p[0], p[1]); std::swap(p[2], p[3]); }
                        const float t0 = 8.0f * float(turned ? n + 1 : n), t1 = 8.0f * float(turned ? n : n + 1);
                        paint.stone(lip ? course.lip.quads : course.arch.quads, p, t0, t1, 24.0f * float(row), 24.0f * float(row + 1), 1.35f);
                    }
                    // Lava in its cracks shows from afar where the way goes on.
                    for (int n = 0; n < 5; ++n) {
                        const float s = (float(n) - 2) * 0.29f, lean = 0.09f * jitter(n, 3250);
                        const Point front = at - way * 118.0f;
                        fissure(lava.quads, front + left * (channel.wide * s) + Point{0, 200 - 14.0f * float(std::abs(n - 2)), 0}, front + left * (channel.wide * (s + lean)) + Point{0, 50, 0}, left, 5.0f, 11.0f, true, n + 6000);
                    }
                    continue;
                }
                const auto tooth = [&](int n, int row) { // Low in the middle, and it grows out of both banks.
                    const float s = float(n) / Teeth * 2 - 1, deep = std::array{-78.0f, -34.0f, 30.0f, 80.0f}[size_t(row)] * (1 + 0.25f * jitter(n, row + 3100));
                    Point p = at + left * (0.62f * channel.wide * s) + way * deep;
                    p[1] = row == 0 || row == 3 ? Foot : BarTop - 10 + 9 * jitter(n, row + 3110) + 120 * s * s * s * s;
                    return p;
                };
                for (int n = 0; n < Teeth; ++n) for (int row = 0; row < 3; ++row)
                    paint.stone(rock.quads, {tooth(n, row), tooth(n + 1, row), tooth(n + 1, row + 1), tooth(n, row + 1)}, 8.0f * float(n), 8.0f * float(n + 1), 12.0f * float(row), 12.0f * float(row + 1), 1.2f);
            }
            // The bed of the lagoon.
            for (int k = 0; k < 2; ++k) {
                const auto bed = [&](int at, float s) { Point p = mix(inner[size_t(at)], outer[size_t(at)], s); p[1] = Foot; return p; };
                const float s0 = 0.5f * float(k), s1 = s0 + 0.5f;
                paint.stone(rock.quads, {bed(i, s0), bed(j, s0), bed(j, s1), bed(i, s1)}, u0, u1, s0 * 150.0f, s1 * 150.0f, 0.7f);
            }
            // Caves: a vault, a mountain over it and a gate at either end.
            constexpr int Ribs = 8;
            const auto top = [&](int at, float s) {
                Point p = mix(level(inner[size_t(at)], Slope[2], at, 2, true), level(outer[size_t(at)], Rim[2], at, 2, false), s);
                p[1] += 90.0f * std::sin(s * Pi);
                return p;
            };
            for (Span cave : Caves) {
                if (i < cave.first || i > cave.last) continue;
                for (int k = 0; k < Ribs; ++k) {
                    const float s0 = float(k) / Ribs, s1 = float(k + 1) / Ribs;
                    if (i < cave.last) {
                        paint.stone(rock.quads, {arch(i, s0), arch(j, s0), arch(j, s1), arch(i, s1)}, u0, u1, 22.0f * float(k), 22.0f * float(k + 1), 0.55f);
                        paint.stone(rock.quads, {top(i, s0), top(j, s0), top(j, s1), top(i, s1)}, u0, u1, 22.0f * float(k), 22.0f * float(k + 1));
                    }
                    if (i == cave.first || i == cave.last)
                        paint.stone(rock.quads, {arch(i, s0), arch(i, s1), top(i, s1), top(i, s0)}, 16.0f * float(k), 16.0f * float(k + 1), 0, 60.0f);
                }
            }
        }
        if (!rock.quads.empty()) course.rock.push_back(std::move(rock));
        if (!lava.quads.empty()) course.lava.push_back(std::move(lava));
    }
    {
        Grove glow;
        for (size_t i = 0; i < veins.size(); ++i) fissure(glow.quads, veins[i].a, veins[i].b, veins[i].wide, 9.0f, 7.0f, true, int(i) + 5000);
        course.lava.push_back(std::move(glow));
        Grove lake; // In the mouth of the volcano.
        for (int i = 0; i < Around; i += 4) {
            const auto edge = [&](int at) { Point p = mix(inner[size_t(wrap(at))], Peak, 0.89f); p[1] = 2060; return p; };
            Point centre = Peak; centre[1] = 2060;
            Painter::flow(lake.quads, {edge(i), edge(i + 2), edge(std::min(i + 4, Around)), centre}, {float(i) * 3, float(i + 2) * 3, float(i + 4) * 3, float(i + 2) * 3}, {0.36f, 0.36f, 0.36f, 0.62f}, {0.8f, 0.8f, 0.8f, 1.0f});
        }
        course.lava.push_back(std::move(lake));
    }

    {
        Grove field, glow;
        for (size_t i = 0; i < course.rocks.size(); ++i) {
            const Course::Rock& rock = course.rocks[i];
            const size_t before = size_t(Pillars[i].at);
            pillar(paint, field.quads, glow.quads, rock.at, rock.wide, unit(middle[before] - middle[before + 2]), int(i) * 17 + 3);
        }
        course.rock.push_back(std::move(field)); course.lava.push_back(std::move(glow));
        lump(paint, course.largeBody.quads, course.largeGlow.quads, LargeSize, 71); lump(paint, course.smallBody.quads, course.smallGlow.quads, SmallSize, 72);
    }

    // A tongue of cold lava to jump from. It goes on below the water, which sinks
    // from lap to lap: the lower the water, the higher the jump.
    {
        const auto& path = course.channels.back().way; // Before the gate: who jumps well goes under.
        const Point way = unit(path[RampOn + 3] - path[RampOn - 1]), left = {way[2], 0, -way[0]}, from = path[RampOn];
        const auto spot = [&](float along, float across, float high) { return from + way * along + left * across + Point{0, high, 0}; };
        const Point a = spot(-250, 236, -112), b = spot(-250, -236, -112), c = spot(540, -228, 112), d = spot(540, 228, 112);
        course.ramp = {a, b, c, d};
        for (const Wall& wall : ramp_sides(course.ramp, float(tide(99)))) course.walls.push_back(wall); // Where they reach farthest.
        course.walls.push_back(shore_wall({c[0], 0, c[2]}, {d[0], 0, d[2]}, spot(900, 0, 0)));
        course.faces.push_back(ride(a, b, c));
        course.faces.push_back(ride(a, c, d));
        Grove ramp;
        // Corners go around as seen from outside: the camera may dip into it
        // behind a jumper and has to see through it from there.
        const Point core = (a + b + c + d) * 0.25f + Point{0, -60, 0};
        const auto face = [&](std::array<Point, 4> p, float u, float v, float dim) {
            if (dot(cross(p[1] - p[0], p[3] - p[0]), p[0] - core) < 0.0f) { std::swap(p[0], p[1]); std::swap(p[2], p[3]); }
            paint.stone(ramp.quads, p, 0, u, 0, v, dim);
        };
        face({b, a, d, c}, 48, 118, 1.25f);
        const auto sunk = [](Point p) { p[1] = Foot; return p; };
        face({sunk(d), sunk(c), c, d}, 43, 46, 0.8f);
        face({sunk(a), sunk(d), d, a}, 118, 46, 0.8f);
        face({sunk(c), sunk(b), b, c}, 118, 46, 0.8f);
        course.rock.push_back(std::move(ramp));
    }

    // Buoys in the order of the lap. 3: start; 6 and 7: to pass on the right
    // and on the left; 11: unseen, on the way.
    const auto buoy = [&](int i, float across, int16_t type) {
        const Point p = middle[size_t(i)] + aside[size_t(i)] * across, way = middle[size_t(wrap(i + 1))] - middle[size_t(wrap(i - 1))];
        const int heading = int(std::lround(std::atan2(way[0], way[2]) * 180.0f / Pi));
        course.buoys.push_back({{int16_t(std::lround(p[0])), int16_t(std::lround(p[2])), type, int16_t((heading + 360) % 360)}});
    };
    buoy(0, 0, 3);
    struct Mark { int at; float across; int16_t type; };
    constexpr std::array Marks = {Mark{6, 170, 6}, Mark{21, -170, 7}, Mark{45, 150, 6}, Mark{54, -150, 7}, Mark{64, 170, 6}, Mark{82, -170, 7}, Mark{106, 150, 6}, Mark{114, -170, 7}};
    for (int i = 4; i < Around - 1; ++i) {
        const auto mark = std::find_if(Marks.begin(), Marks.end(), [&](const Mark& m) { return m.at == i; });
        const auto lead = std::find_if(Leads.begin(), Leads.end(), [&](const Lead& l) { return l.at == i; });
        if (mark != Marks.end()) buoy(i, mark->across, mark->type);
        else if (lead != Leads.end()) buoy(i, lead->across, 11);
        else if (i > Leads.front().at && i < Leads.back().at) continue;
        else if (i % 5 == 0) buoy(i, 0, 11);
    }

    // What lies where. The game shifts by powers of two to find a square.
    constexpr int32_t Shift = std::countr_zero(uint32_t(Cell)), Row = std::countr_zero(uint32_t(Cells));
    std::vector<std::vector<uint8_t>> walls(size_t(Cells * Cells));
    for (size_t i = 0; i < course.walls.size(); ++i) {
        const auto& w = course.walls[i].values;
        cover(w[0], w[1], w[0] + w[4] * w[6], w[1] + w[5] * w[6], [&](size_t cell) { walls[cell].push_back(uint8_t(i + 1)); });
    }
    std::vector<std::vector<uint16_t>> faces(size_t(Cells * Cells));
    for (size_t i = 0; i < course.faces.size(); ++i) {
        const auto& f = course.faces[i].values; // Its corners lie no farther than this from the first.
        const float far = 960.0f;
        cover(f[0] - far, f[2] - far, f[0] + far, f[2] + far, [&](size_t cell) { faces[cell].push_back(uint16_t(i + 1)); });
    }
    course.wallGrid.header = {Low, Low + Size, Size, Low, Low + Size, Size, Cells, Row, Cells, Row, Cell, Shift, Cell, Shift, std::bit_cast<int32_t>(20.0f), 0};
    course.faceGrid.header = {Low, Low, Low + Size, Low + Size, Size, Size, Cells, Cells, Row, Row, Cell, Cell, Shift, Shift, 0};
    course.wallGrid.lists = {0}; // Shared by all squares without a wall.
    course.faceGrid.lists = {0};
    for (const auto& list : walls) {
        course.wallGrid.cells.push_back(list.empty() ? int16_t(0) : int16_t(course.wallGrid.lists.size()));
        if (!list.empty()) { course.wallGrid.lists.insert(course.wallGrid.lists.end(), list.begin(), list.end()); course.wallGrid.lists.push_back(0); }
    }
    for (const auto& list : faces) {
        course.faceGrid.cells.push_back(list.empty() ? uint16_t(0) : uint16_t(course.faceGrid.lists.size()));
        if (!list.empty()) { course.faceGrid.lists.insert(course.faceGrid.lists.end(), list.begin(), list.end()); course.faceGrid.lists.push_back(0); }
    }
    return course;
}
}
