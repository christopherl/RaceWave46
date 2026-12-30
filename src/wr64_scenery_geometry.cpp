#include "wr64_scenery_geometry.hpp"
#include "common/rt64_wr64_wind.h"

#include <algorithm>
#include <cmath>

namespace wr64::scenery_geometry {
namespace {
constexpr float Pi = 3.14159265f;
constexpr float Spacing = 175.0f, ShoreHeight = 12.0f;
constexpr size_t TreesPerGrove = 4;

// Every run plants the same wood.
struct Dice {
    uint32_t state;
    float roll() {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return float(state >> 8) / float(1u << 24);
    }
    float between(float low, float high) { return low + (high - low) * roll(); }
};

Point operator+(Point a, Point b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Point operator*(Point a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
Point cross(Point a, Point b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Point unit(Point a) {
    const float length = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    return length > 1e-6f ? a * (1.0f / length) : Point{0, 1, 0};
}

// Height of the ground below a point, or no ground there.
bool height(const std::vector<Ground>& ground, float x, float z, float& y) {
    bool found = false;
    for (const Ground& g : ground) {
        const float ux = g[1][0] - g[0][0], uz = g[1][2] - g[0][2], vx = g[2][0] - g[0][0], vz = g[2][2] - g[0][2];
        const float area = ux * vz - uz * vx;
        if (std::fabs(area) < 1.0f) continue;
        const float px = x - g[0][0], pz = z - g[0][2];
        const float s = (px * vz - pz * vx) / area, t = (ux * pz - uz * px) / area;
        if (s < 0 || t < 0 || s + t > 1) continue;
        const float here = g[0][1] + s * (g[1][1] - g[0][1]) + t * (g[2][1] - g[0][1]);
        if (!found || here > y) y = here;
        found = true;
    }
    return found;
}

int16_t whole(float value) { return int16_t(std::lround(std::clamp(value, -32000.0f, 32000.0f))); }
Vertex vertex(Point p, float u, float v, Point tint, float light) {
    Vertex out;
    for (int i = 0; i < 3; ++i) {
        out.position[i] = whole(p[i]);
        out.color[i] = uint8_t(std::clamp(tint[i] * light * 255.0f, 0.0f, 255.0f));
    }
    out.texcoord = {whole(u * 32.0f), whole(v * 32.0f)};
    return out;
}

// The texture: leaves up to texel 46, bark behind.
constexpr float LeafLeft = 0.5f, LeafRight = 45.0f, BarkLeft = 47.5f, BarkRight = 63.0f, Bottom = 31.5f;

void tree(Grove& grove, Point foot, float size, Dice& dice) {
    const float trunk = size * dice.between(0.26f, 0.36f), reach = size * dice.between(0.29f, 0.37f), tall = (size - trunk) * 0.55f;
    const Point lean = {dice.between(-0.07f, 0.07f) * size, 0, dice.between(-0.07f, 0.07f) * size};
    const Point middle = foot + Point{lean[0], trunk + tall * 0.84f, lean[2]};
    // Every tree has its own green, from cool to a little yellow.
    const float warm = dice.between(0.0f, 1.0f), bright = dice.between(0.86f, 1.08f);
    const Point leaves = {bright * (0.60f + 0.22f * warm), bright * 0.82f, bright * (0.80f - 0.18f * warm)}, bark = {0.92f, 0.90f, 0.88f};
    const float turn = dice.between(0, 2 * Pi);
    const auto moved = [&](Vertex v, Point p, float flutter) {
        const float up = std::clamp((p[1] - foot[1]) / size, 0.0f, 1.0f);
        v.motion = RT64::wr64WindFlag(0.42f * (size / 400.0f) * std::pow(up, 1.5f), flutter);
        return v;
    };

    // A limb from a to b that gets thinner on its way.
    const auto limb = [&](Point a, Point b, float from, float to, int sides, float repeat) {
        const auto ring = [&](int s, bool end) {
            const float angle = turn + 2 * Pi * float(s) / float(sides), wide = end ? to : from;
            const Point p = (end ? b : a) + Point{std::cos(angle) * wide, 0, std::sin(angle) * wide};
            return moved(vertex(p, (s & 1) ? BarkRight : BarkLeft, end ? 0.5f : 0.5f + 31.0f * repeat, bark, (end ? 0.62f : 0.80f) + 0.26f * std::cos(angle - 0.8f)), p, 0);
        };
        for (int s = 0; s < sides; ++s) grove.quads.push_back({ring(s, true), ring(s + 1, true), ring(s + 1, false), ring(s, false)});
    };
    const Point knee = foot + Point{lean[0] * 0.15f, trunk * 0.22f, lean[2] * 0.15f}, fork = foot + Point{lean[0] * 0.7f, trunk * 1.12f, lean[2] * 0.7f};
    limb(foot + Point{0, -0.10f * trunk, 0}, knee, size * 0.058f, size * 0.034f, 6, 0.4f);
    limb(knee, fork, size * 0.034f, size * 0.024f, 6, 1.0f);
    for (int i = 0; i < 2; ++i) {
        const float angle = turn + 1.2f + Pi * (float(i) + dice.between(-0.2f, 0.2f));
        limb(foot + Point{lean[0] * 0.5f, trunk * 0.80f, lean[2] * 0.5f}, middle + Point{std::cos(angle) * reach * 0.52f, -tall * 0.22f, std::sin(angle) * reach * 0.52f},
            size * 0.016f, size * 0.007f, 3, 1.0f);
    }

    // Bunches of leaves all over a round crown, darker ones within.
    const auto bunch = [&](Point center, Point out, float half, float roll, float depth, float flutter) {
        const Point side = unit(cross({0, 1, 0.01f}, out)), up = cross(out, side);
        const Point right = side * std::cos(roll) + up * std::sin(roll), top = up * std::cos(roll) + side * -std::sin(roll);
        Quad quad;
        const float corner[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
        const bool flip = dice.roll() < 0.5f;
        for (int i = 0; i < 4; ++i) {
            const Point p = center + right * (corner[i][0] * half) + top * (corner[i][1] * half * 0.74f);
            const float high = std::clamp((p[1] - middle[1]) / (tall * 2.2f) + 0.5f, 0.0f, 1.0f);
            quad[i] = moved(vertex(p, (corner[i][0] > 0) != flip ? LeafRight : LeafLeft, corner[i][1] > 0 ? 0.0f : Bottom, leaves, depth * (0.56f + 0.46f * high)), p, flutter);
        }
        grove.quads.push_back(quad);
    };
    for (int i = 0; i < 3; ++i) {
        const float angle = turn + Pi * float(i) / 3.0f;
        bunch(middle + Point{0, -0.05f * tall, 0}, {std::cos(angle), 0.1f, std::sin(angle)}, reach * 0.98f, 0, 0.55f, 0.10f);
    }
    constexpr int Bunches = 14;
    for (int i = 0; i < Bunches; ++i) {
        const float up = 0.96f - 1.50f * (float(i) + 0.5f) / Bunches, around = turn + 2.3999632f * float(i) + dice.between(-0.3f, 0.3f);
        const float flat = std::sqrt(std::max(1.0f - up * up, 0.0f)), far = dice.between(0.55f, 0.76f);
        const Point way = {std::cos(around) * flat, up, std::sin(around) * flat};
        const Point center = middle + Point{way[0] * reach * far, way[1] * tall * far, way[2] * reach * far};
        // Never flat on top, where they would show their edge.
        bunch(center, unit({way[0] + dice.between(-0.25f, 0.25f), way[1] * 0.42f + 0.16f, way[2] + dice.between(-0.25f, 0.25f)}),
            reach * dice.between(0.50f, 0.72f), dice.between(-0.6f, 0.6f), dice.between(0.84f, 1.08f), dice.between(0.25f, 0.55f));
    }
}
}

std::vector<Grove> plant(const std::vector<Edge>& walls, const std::vector<Ground>& ground) {
    std::vector<Grove> groves;
    Dice dice{0x5EED1234u};
    size_t planted = 0;
    const auto place = [&](float x, float z, float size) {
        float y = 0;
        if (!height(ground, x, z, y) || y < ShoreHeight) return false;
        if (planted++ % TreesPerGrove == 0 || groves.empty()) groves.emplace_back();
        tree(groves.back(), {x, y, z}, size, dice);
        return true;
    };
    for (const Edge& wall : walls) {
        const float dx = wall.b[0] - wall.a[0], dz = wall.b[2] - wall.a[2], length = std::hypot(dx, dz);
        if (length < 60.0f) continue;
        const int count = std::max(1, int(std::lround(length / Spacing)));
        const float nx = -dz / length, nz = dx / length;
        for (int i = 0; i < count; ++i) {
            const float t = (float(i) + dice.between(0.25f, 0.75f)) / float(count);
            const float x = wall.a[0] + dx * t, z = wall.a[2] + dz * t, away = dice.between(35.0f, 95.0f);
            // The ground lies on one side only.
            const float size = dice.between(340.0f, 455.0f);
            const float side = place(x + nx * away, z + nz * away, size) ? 1.0f : place(x - nx * away, z - nz * away, size) ? -1.0f : 0.0f;
            // Every other one has a smaller neighbor closer to the shore.
            if (side != 0.0f && dice.roll() < 0.45f) {
                const float closer = side * dice.between(170.0f, 250.0f), along = dice.between(-70.0f, 70.0f) / length;
                place(x + nx * closer + dx * along, z + nz * closer + dz * along, dice.between(210.0f, 310.0f));
            }
        }
    }
    for (Grove& grove : groves) {
        grove.low = {1e9f, 1e9f, 1e9f}; grove.high = {-1e9f, -1e9f, -1e9f};
        for (const Quad& quad : grove.quads) for (const Vertex& v : quad) for (int i = 0; i < 3; ++i) {
            grove.low[i] = std::min(grove.low[i], float(v.position[i]));
            grove.high[i] = std::max(grove.high[i], float(v.position[i]));
        }
    }
    return groves;
}

namespace {
Point operator-(Point a, Point b) { return a + b * -1.0f; }
float dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point between(Point a, Point b, float t) { return a + (b - a) * t; }
}

std::vector<Palm> palms_of(const std::vector<Ground>& triangles) {
    struct Box { Point low, high; };
    std::vector<Box> boxes;
    const auto near = [](const Box& a, const Box& b) {
        return std::hypot(a.low[0] + a.high[0] - b.low[0] - b.high[0], a.low[2] + a.high[2] - b.low[2] - b.high[2]) < 2 * 90.0f;
    };
    const auto join = [](Box& a, const Box& b) {
        for (int i = 0; i < 3; ++i) { a.low[i] = std::min(a.low[i], b.low[i]); a.high[i] = std::max(a.high[i], b.high[i]); }
    };
    // The two halves of a picture share its box; the pictures of a palm its middle.
    for (const Ground& t : triangles) {
        Box box{t[0], t[0]};
        join(box, {t[1], t[1]}); join(box, {t[2], t[2]});
        boxes.push_back(box);
    }
    std::vector<Palm> palms;
    while (!boxes.empty()) {
        Box whole = boxes.back(), first = whole;
        boxes.pop_back();
        std::vector<Box> parts{whole};
        for (size_t i = 0; i < boxes.size();) {
            if (!near(first, boxes[i])) { ++i; continue; }
            join(whole, boxes[i]);
            parts.push_back(boxes[i]);
            boxes[i] = boxes.back();
            boxes.pop_back();
        }
        const float size = whole.high[1] - whole.low[1];
        if (size < 120.0f || size > 900.0f) continue;
        // Where the parts at its foot and at its top have their middle.
        Point foot{}, crown{};
        float feet = 0, crowns = 0;
        for (const Box& part : parts) {
            const Point middle = (part.low + part.high) * 0.5f;
            if (part.low[1] < whole.low[1] + size * 0.25f) { foot = foot + middle; ++feet; }
            if (part.high[1] > whole.high[1] - size * 0.25f) { crown = crown + middle; ++crowns; }
        }
        if (feet == 0 || crowns == 0) continue;
        Palm palm{foot * (1 / feet), crown * (1 / crowns), size};
        palm.foot[1] = whole.low[1];
        palm.crown[1] = whole.low[1] + size * 0.77f;
        palms.push_back(palm);
    }
    return palms;
}

void grow(const Palm& palm, std::vector<Quad>& out) {
    // The place decides how it grows, so it is the same palm every time.
    Dice dice{(uint32_t(int32_t(palm.foot[0])) * 73856093u) ^ (uint32_t(int32_t(palm.foot[2])) * 19349663u) ^ 0x9A1Fu};
    if (dice.state == 0) dice.state = 1;
    for (int i = 0; i < 4; ++i) dice.roll();
    // Rows of the picture: the frond with its rib in the middle, then bark.
    constexpr float Rib = 10.0f, FrondEdge = 9.4f, BarkTop = 22.0f, BarkBottom = 31.4f, Right = 63.4f;
    const float size = palm.size * dice.between(0.93f, 1.09f), way = dice.between(0, 2 * Pi), lean = size * dice.between(0.07f, 0.17f);
    const Point aside = {std::cos(way) * lean, 0, std::sin(way) * lean};
    const Point foot = palm.foot + aside * -0.55f, top = palm.crown + aside * 0.45f + Point{0, size - palm.size, 0};
    const auto bend = [&](float y) {
        const float share = std::pow(std::clamp((y - foot[1]) / (top[1] - foot[1]), 0.0f, 1.0f), 1.5f);
        return share * 0.85f * std::clamp(size / 480.0f, 0.45f, 1.0f);
    };
    const auto moved = [&](Vertex v, float bends, float flutter) { v.motion = RT64::wr64WindFlag(bends, flutter); return v; };

    // The trunk leaves the ground at a slant and straightens up.
    constexpr int Rings = 6, Sides = 7;
    const float tone = dice.between(0.88f, 1.08f);
    const auto stem = [&](float t) {
        const float across = 1 - (1 - t) * (1 - t);
        return Point{foot[0] + (top[0] - foot[0]) * across, foot[1] + (top[1] - foot[1]) * t, foot[2] + (top[2] - foot[2]) * across};
    };
    const auto ring = [&](int r, int s, float u) {
        const float t = float(r) / Rings, angle = way + 2 * Pi * float(s % Sides) / Sides;
        const float wide = size * (0.0185f + 0.009f * (1 - t) + 0.017f * std::pow(1 - t, 6.0f));
        Point p = stem(t) + Point{std::cos(angle) * wide, 0, std::sin(angle) * wide};
        if (r == 0) p[1] -= size * 0.06f; // Below the slope it stands on.
        const float light = (0.78f + 0.24f * std::cos(angle - 0.8f)) * (t > 0.9f ? 0.62f : 1.0f);
        return moved(vertex(p, u, s & 1 ? BarkBottom : BarkTop, {tone, tone * 0.95f, tone * 0.88f}, light), r == 0 ? 0 : bend(stem(t)[1]), 0);
    };
    for (int r = 0; r < Rings; ++r) for (int s = 0; s < Sides; ++s)
        out.push_back({ring(r, s, 0.5f), ring(r, s + 1, 0.5f), ring(r + 1, s + 1, Right), ring(r + 1, s, Right)});

    // Fronds all around: young ones stand up, old ones hang and turn yellow.
    constexpr int Fronds = 17, Steps = 4;
    const float full = bend(top[1]), turn = dice.between(0, 2 * Pi);
    const float cool = dice.between(0.0f, 1.0f);
    for (int f = 0; f < Fronds; ++f) {
        const float age = (float(f) + 0.5f) / Fronds, around = turn + 2.3999632f * float(f) + dice.between(-0.25f, 0.25f);
        const bool dry = f == Fronds - 1;
        float rise = (72.0f - 88.0f * std::pow(age, 0.85f) + dice.between(-7.0f, 7.0f)) * Pi / 180;
        const float drop = (dry ? 62.0f : 58.0f + 34.0f * age + dice.between(-8.0f, 8.0f)) * Pi / 180;
        const float length = size * dice.between(0.34f, 0.40f) * (0.78f + 0.30f * std::sin(Pi * std::min(age * 1.15f, 1.0f)));
        const float half = size * dice.between(0.062f, 0.074f), twist = dice.between(-0.22f, 0.22f);
        if (dry) rise = -35.0f * Pi / 180;
        const Point out0 = {std::cos(around), 0, std::sin(around)}, side = {-out0[2], 0, out0[0]};
        const Point tint = dry ? Point{1.25f, 0.80f, 0.55f} : Point{0.80f + 0.32f * age - 0.10f * cool, 0.98f - 0.08f * age, 0.80f + 0.12f * cool};
        struct Section { Vertex left, rib, right; };
        std::array<Section, Steps + 1> sections;
        Point p = top;
        for (int s = 0; s <= Steps; ++s) {
            const float t = float(s) / Steps, angle = rise - drop * std::pow(t, 1.15f);
            const Point along = out0 * std::cos(angle) + Point{0, std::sin(angle), 0};
            const Point up = out0 * -std::sin(angle) + Point{0, std::cos(angle), 0};
            // Both halves hang from the rib like a roof, and more so toward the tip.
            const float fold = 0.42f + 0.38f * t, wide = std::cos(fold) * half, low = std::sin(fold) * half;
            const Point across = side * std::cos(twist * t) + up * std::sin(twist * t);
            const float shade = (0.70f + 0.58f * std::min(1.0f, t * 1.6f)) * (1.08f - 0.24f * age);
            const float sun = 0.12f * std::cos(around + Pi / 2 - 0.8f), u = 0.5f + (Right - 0.5f) * t, shiver = 0.55f * t * t;
            sections[s] = {moved(vertex(p + across * wide + up * -low, u, Rib - FrondEdge, tint, shade * (0.90f + sun)), full, shiver),
                moved(vertex(p, u, Rib, tint, shade * 1.08f), full, shiver),
                moved(vertex(p + across * -wide + up * -low, u, Rib + FrondEdge, tint, shade * (0.90f - sun)), full, shiver)};
            p = p + along * (length / Steps);
        }
        for (int s = 0; s < Steps; ++s) {
            const Section &a = sections[s], &b = sections[s + 1];
            out.push_back({a.left, b.left, b.rib, a.rib});
            out.push_back({a.rib, b.rib, b.right, a.right});
        }
    }
    // Coconuts below the crown.
    const int nuts = 3 + int(dice.roll() * 3);
    for (int n = 0; n < nuts; ++n) {
        const float around = turn + 2 * Pi * (float(n) + dice.between(-0.2f, 0.2f)) / float(nuts), r = size * 0.017f;
        const Point c = top + Point{std::cos(around) * size * 0.030f, -size * 0.022f, std::sin(around) * size * 0.030f};
        const auto at = [&](float x, float y, float z, float light) {
            return moved(vertex(c + Point{x * r, y * r, z * r}, 8 + x * 2, 26 + y * 2, {0.72f, 0.62f, 0.38f}, light), full, 0);
        };
        for (int s = 0; s < 4; ++s) {
            const float a = Pi * 0.5f * float(s), b = a + Pi * 0.5f, m = a + Pi * 0.25f;
            const Vertex left = at(std::cos(a), 0, std::sin(a), 0.75f), right = at(std::cos(b), 0, std::sin(b), 0.75f);
            out.push_back({at(0, 1.15f, 0, 0.95f), left, at(std::cos(m) * 0.75f, -0.75f, std::sin(m) * 0.75f, 0.5f), right});
        }
    }
}

namespace {

Vertex lit(Point p, std::array<float, 2> texel, Point normal) {
    Vertex v;
    for (int i = 0; i < 3; ++i) {
        v.position[i] = whole(p[i]);
        v.color[i] = uint8_t(int8_t(std::lround(normal[i] * 119.0f)));
    }
    v.texcoord = {whole(texel[0] * 32.0f), whole(texel[1] * 32.0f)};
    return v;
}
// The corners run around the face; the order that shows its front is found here.
void face(std::vector<Quad>& out, const std::array<Point, 4>& p, const std::array<std::array<float, 2>, 4>& texel, Point normal, bool turned) {
    Quad quad;
    const bool front = dot(cross(p[1] - p[0], p[2] - p[0]), normal) > 0.0f;
    for (int i = 0; i < 4; ++i) {
        const int k = front != turned ? i : 3 - i;
        quad[i] = lit(p[k], texel[k], normal);
    }
    out.push_back(quad);
}
}

bool wall_of(const std::array<WallCorner, 4>& c, Point outward, Wall& wall) {
    int first = 0;
    for (int i = 1; i < 4; ++i)
        if (c[i].position[1] + c[(i + 1) & 3].position[1] < c[first].position[1] + c[(first + 1) & 3].position[1]) first = i;
    for (int i = 0; i < 4; ++i) wall.corners[i] = c[(first + i) & 3];
    const auto& w = wall.corners;
    const float width = std::hypot(w[1].position[0] - w[0].position[0], w[1].position[2] - w[0].position[2]);
    if (std::min(w[2].position[1], w[3].position[1]) - std::max(w[0].position[1], w[1].position[1]) < 20.0f || width < 20.0f) return false;
    // Only pictures that stand upright.
    if (std::fabs(w[3].texel[1] - w[0].texel[1]) < 4.0f || std::fabs(w[1].texel[0] - w[0].texel[0]) < 1.0f ||
        std::fabs(w[1].texel[1] - w[0].texel[1]) > 0.2f * std::fabs(w[3].texel[1] - w[0].texel[1])) return false;
    const Point seen = unit(cross(w[1].position - w[0].position, w[3].position - w[0].position));
    wall.outward = dot(seen, outward) < 0.0f ? seen * -1.0f : seen;
    // Which way around the game draws the front.
    wall.turned = dot(unit(cross(c[1].position - c[0].position, c[2].position - c[0].position)), wall.outward) < 0.0f;
    return std::fabs(wall.outward[1]) < 0.9f;
}

void raise(const Wall& wall, const Relief& relief, float pictureHeight, std::vector<Quad>& out) {
    constexpr float PictureWidth = 32.0f;
    const auto& c = wall.corners;
    const bool band = relief.across[0] == relief.across[1];
    const auto at = [&](float s, float t) {
        return between(between(c[0].position, c[1].position, s), between(c[3].position, c[2].position, s), t);
    };
    const float left0 = c[0].texel[1], left1 = c[3].texel[1], right0 = c[1].texel[1], right1 = c[2].texel[1];
    const float low0 = c[0].texel[0], low1 = c[1].texel[0], high0 = c[3].texel[0], high1 = c[2].texel[0];
    if (std::fabs(right1 - right0) < 1.0f || std::fabs(high1 - high0) < 1.0f) return;
    const Point rise = c[3].position - c[0].position;
    const float scale = std::sqrt(dot(rise, rise)) / std::fabs(left1 - left0), depth = std::clamp(relief.depth * scale, 2.0f, 16.0f);

    // One solid between two heights and two places along the wall; the shares
    // may differ at both ends, as towers get narrower upward.
    const auto solid = [&](std::array<float, 2> s0, std::array<float, 2> s1, std::array<float, 2> t0, std::array<float, 2> t1,
        std::array<float, 2> u, std::array<float, 2> v) {
        const std::array<Point, 4> base = {at(s0[0], t0[0]), at(s1[0], t0[1]), at(s1[1], t1[1]), at(s0[1], t1[0])};
        std::array<Point, 4> top = base;
        for (Point& p : top) p = p + wall.outward * depth;
        const std::array<std::array<float, 2>, 4> texel = {{{u[0], v[0]}, {u[1], v[0]}, {u[1], v[1]}, {u[0], v[1]}}};
        const Point along = unit(base[1] - base[0]), up = unit(base[3] - base[0]);
        face(out, top, texel, wall.outward, wall.turned);
        const Point sides[4] = {up * -1.0f, along, up, along * -1.0f};
        for (int i = 0; i < 4; ++i) {
            const int k = (i + 1) & 3;
            face(out, {base[i], base[k], top[k], top[i]}, {texel[i], texel[k], texel[k], texel[i]}, sides[i], wall.turned);
        }
    };
    // Where a texel lies between both ends.
    const auto share = [](float value, float from, float to) { return (value - from) / (to - from); };
    const auto each = [&](std::array<float, 2> range, float period, float from, float to, auto&& piece) {
        const float low = std::min(from, to), high = std::max(from, to);
        for (float shift = std::floor((low - range[1]) / period) * period; shift + range[0] < high; shift += period) {
            const float a = std::max(shift + range[0], low), b = std::min(shift + range[1], high);
            if (b - a > 0.4f * (range[1] - range[0])) piece(a, b);
        }
    };
    const auto clipped = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    if (band) {
        each(relief.up, pictureHeight, left0, left1, [&](float a, float b) {
            if ((left1 < left0) == (a < b)) std::swap(a, b); // From below upward.
            solid({0, 0}, {1, 1}, {clipped(share(a, left0, left1)), clipped(share(a, right0, right1))},
                {clipped(share(b, left0, left1)), clipped(share(b, right0, right1))}, {low0, low1}, {a, b});
        });
        return;
    }
    each(relief.across, PictureWidth, low0, low1, [&](float a, float b) {
        if ((low1 < low0) == (a < b)) std::swap(a, b); // From left to right.
        const std::array<float, 2> s0 = {clipped(share(a, low0, low1)), clipped(share(a, high0, high1))}, s1 = {clipped(share(b, low0, low1)), clipped(share(b, high0, high1))};
        if (relief.up[0] == relief.up[1]) { solid(s0, s1, {0, 0}, {1, 1}, {a, b}, {left0, left1}); return; }
        each(relief.up, pictureHeight, left0, left1, [&](float c0, float c1) {
            if ((left1 < left0) == (c0 < c1)) std::swap(c0, c1);
            const float t0 = clipped(share(c0, left0, left1)), t1 = clipped(share(c1, left0, left1));
            solid({s0[0] + (s0[1] - s0[0]) * t0, s0[0] + (s0[1] - s0[0]) * t1}, {s1[0] + (s1[1] - s1[0]) * t0, s1[0] + (s1[1] - s1[0]) * t1},
                {t0, t0}, {t1, t1}, {a, b}, {c0, c1});
        });
    });
}

void moor(const Wall& wall, std::vector<Quad>& out) {
    constexpr float Apart = 210.0f, Radius = 9.0f, Above = 30.0f, Ahead = 5.0f;
    constexpr int Sides = 6, Links = 4;
    const auto& c = wall.corners;
    const Point ahead = unit({wall.outward[0], 0, wall.outward[2]});
    const float length = std::hypot(c[1].position[0] - c[0].position[0], c[1].position[2] - c[0].position[2]);
    const int spans = std::max(1, int(std::lround(length / Apart)));
    // The last pile belongs to the next wall.
    for (int i = 0; i < spans; ++i) {
        const auto place = [&](int k) { return between(c[3].position, c[2].position, float(k) / float(spans)) + ahead * Ahead; };
        const Point top = place(i), next = place(i + 1);
        const float foot = between(c[0].position, c[1].position, float(i) / float(spans))[1];
        const auto ring = [&](int s) {
            const float angle = 2 * Pi * float(s) / Sides;
            return Point{std::cos(angle), 0, std::sin(angle)};
        };
        const Point head = top + Point{0, Above, 0}, root = {top[0], foot, top[2]};
        for (int s = 0; s < Sides; ++s) {
            const Point a = ring(s), b = ring(s + 1), middle = unit(a + b);
            const float left = (s & 1) ? BarkRight : BarkLeft, right = (s & 1) ? BarkLeft : BarkRight;
            face(out, {root + a * Radius, root + b * Radius, head + b * Radius, head + a * Radius}, {{{left, Bottom}, {right, Bottom}, {right, 0.5f}, {left, 0.5f}}}, middle, wall.turned);
        }
        for (int half = 0; half < 2; ++half)
            face(out, {head + ring(half * 3) * Radius, head + ring(half * 3 + 1) * Radius, head + ring(half * 3 + 2) * Radius, head + ring(half * 3 + 3) * Radius},
                {{{49, 2}, {54, 2}, {59, 2}, {62, 2}}}, {0, 1, 0}, wall.turned);
        const Point along = unit(next - top), side = unit(cross(along, {0, 1, 0}));
        const auto rope = [&](int k) {
            const float t = float(k) / Links;
            return between(top, next, t) + Point{0, Above - 9.0f - 4.0f * t * (1 - t) * 13.0f, 0};
        };
        const Point edge[3] = {Point{0, 1.9f, 0}, side * 1.7f + Point{0, -1.2f, 0}, side * -1.7f + Point{0, -1.2f, 0}};
        for (int k = 0; k < Links; ++k) for (int e = 0; e < 3; ++e) {
            const Point a = edge[e], b = edge[(e + 1) % 3];
            face(out, {rope(k) + a, rope(k + 1) + a, rope(k + 1) + b, rope(k) + b}, {{{50, 1}, {50, 14}, {53, 14}, {53, 1}}}, unit(a + b), wall.turned);
        }
    }
}
}
