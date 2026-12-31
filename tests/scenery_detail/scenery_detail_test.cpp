#include "wr64_scenery_geometry.hpp"
#include "wr64_palm_texture.hpp"
#include "wr64_tree_texture.hpp"
#include "common/rt64_wr64_wind.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace wr64::scenery_geometry;
namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", what); std::exit(1); }
}

void trees() {
    const std::vector<Edge> walls = {{{0, 50, 0}, {2000, 50, 0}}};
    // Ground on one side only.
    const std::vector<Ground> ground = {Ground{Point{-500, 50, 0}, Point{2500, 50, 0}, Point{2500, 50, 900}}, Ground{Point{-500, 50, 0}, Point{2500, 50, 900}, Point{-500, 50, 900}}};
    const auto groves = plant(walls, ground);
    require(!groves.empty(), "a wall with ground before it gets trees");
    size_t quads = 0, moving = 0;
    for (const Grove& grove : groves) for (const Quad& quad : grove.quads) {
        ++quads;
        for (const Vertex& v : quad) {
            for (int i = 0; i < 3; ++i) require(v.position[i] >= grove.low[i] && v.position[i] <= grove.high[i], "a grove's box holds all of it");
            require(v.texcoord[0] >= 0 && v.texcoord[0] < 64 * 32 && v.texcoord[1] >= 0 && v.texcoord[1] < 32 * 32, "leaves stay on their picture");
            if (v.motion) { ++moving; require((v.motion & 0xF000) == RT64::Wr64WindMark, "motion carries the mark"); }
            if (v.position[1] < 45) require(v.motion == 0, "roots stand still");
        }
    }
    require(quads < 700 && moving > quads, "trees are light enough and sway");
    const auto again = plant(walls, ground);
    require(again.size() == groves.size() && again[0].quads.size() == groves[0].quads.size() &&
        again[0].quads[0][0].position == groves[0].quads[0][0].position, "the same wood grows every time");
    require(plant(walls, {}).empty(), "no trees without ground");
    require(plant(walls, {Ground{Point{-500, 0, 0}, Point{2500, 0, 0}, Point{2500, 0, 900}}}).empty(), "no trees in the water");
}

void palms() {
    // Two crossed pictures, as the game draws a palm, beside another in three parts.
    const auto picture = [](std::vector<Ground>& out, Point a, Point b, float high) {
        const Point c{b[0], b[1] + high, b[2]}, d{a[0], a[1] + high, a[2]};
        out.push_back({a, b, c}); out.push_back({a, c, d});
    };
    std::vector<Ground> painted;
    picture(painted, {-50, 40, 0}, {50, 40, 0}, 200); picture(painted, {0, 40, -50}, {0, 40, 50}, 200);
    picture(painted, {1000, 20, 0}, {1024, 20, 0}, 349);
    picture(painted, {892, 289, 0}, {1132, 289, 0}, 120); picture(painted, {892, 409, 0}, {1132, 409, 0}, 120);
    auto found = palms_of(painted);
    require(found.size() == 2, "each palm is found once");
    if (found[0].size > found[1].size) std::swap(found[0], found[1]);
    require(std::fabs(found[0].size - 200) < 1 && std::fabs(found[1].size - 509) < 1, "with its size");
    require(std::fabs(found[0].foot[0]) < 1 && std::fabs(found[0].foot[1] - 40) < 1 && std::fabs(found[1].crown[0] - 1012) < 1, "and in its place");
    require(palms_of({}).empty(), "no palms without pictures");
    for (const Palm& palm : found) {
        std::vector<Quad> quads, again;
        grow(palm, quads); grow(palm, again);
        require(quads.size() > 100 && quads.size() < 260, "a palm is light enough");
        require(again.size() == quads.size() && again[60][2].position == quads[60][2].position, "it grows the same every time");
        size_t still = 0, moving = 0;
        for (const Quad& quad : quads) for (const Vertex& v : quad) {
            require(std::fabs(v.position[0] - palm.foot[0]) < palm.size * 0.65f && std::fabs(v.position[2] - palm.foot[2]) < palm.size * 0.65f, "it stays in its place");
            require(v.position[1] > palm.foot[1] - palm.size * 0.1f && v.position[1] < palm.foot[1] + palm.size * 1.25f, "it is as high as the painted one");
            require(v.texcoord[0] >= 0 && v.texcoord[0] < 64 * 32 && v.texcoord[1] >= 0 && v.texcoord[1] < 32 * 32, "it stays on its picture");
            v.motion ? ++moving : ++still;
        }
        require(still > 0 && moving > still * 5, "only its foot stands still");
    }
    int clear = 0;
    for (int i = 0; i < 2048; ++i) { clear += !(PalmTexels[i] & 1); require(i / 64 < 22 || (PalmTexels[i] & 1), "bark is solid"); }
    require(clear > 200 && clear < 1100, "fronds are cut out");
}

Wall wall(float width, float height) {
    const std::array<WallCorner, 4> c = {WallCorner{{0, 0, 0}, {0, 64}}, WallCorner{{width, 0, 0}, {64, 64}},
        WallCorner{{width, height, 0}, {64, 0}}, WallCorner{{0, height, 0}, {0, 0}}};
    Wall w;
    require(wall_of(c, {0, 0, 1}, w), "an upright wall is found");
    require(w.outward[2] > 0.99f, "it faces outward");
    return w;
}

void reliefs() {
    const Wall w = wall(256, 256);
    for (const Relief& relief : {Relief{0, {0, 0}, {29, 35}, 2}, Relief{0, {28, 36}, {0, 0}, 1}, Relief{0, {8, 24}, {25, 28}, 1.5f}}) {
        std::vector<Quad> out;
        raise(w, relief, 32, out);
        require(!out.empty() && out.size() % 5 == 0, "whole solids are raised");
        for (const Quad& quad : out) for (const Vertex& v : quad) {
            require(v.position[0] >= -1 && v.position[0] <= 257 && v.position[1] >= -1 && v.position[1] <= 257, "they stay on the wall");
            require(v.position[2] >= 0 && v.position[2] <= 16, "they come out of its front only");
            // Four units to a texel, the picture's top on the wall's top.
            require(std::abs(v.texcoord[0] / 32.0f * 4 - v.position[0]) < 1.1f && std::abs(256 - v.texcoord[1] / 32.0f * 4 - v.position[1]) < 1.1f, "the picture does not shift");
        }
        // The front of a solid runs around as the wall does.
        const auto& q = out[0];
        const float ax = q[1].position[0] - q[0].position[0], ay = q[1].position[1] - q[0].position[1], bx = q[2].position[0] - q[0].position[0], by = q[2].position[1] - q[0].position[1];
        require((ax * by - ay * bx > 0) != w.turned, "fronts are not culled");
    }
    std::vector<Quad> piles, glow, panes, green;
    moor(w, piles, glow);
    require(!piles.empty() && !glow.empty() && glow.size() % 4 == 0, "a quay gets piles and lanterns");
    // Two pictures of one window each across, two up: all of them, none, or some.
    illuminate(w, {0, {8, 24}, {8, 24}, 2, 1.0f}, 32, panes);
    require(panes.size() == 8, "every window has its panes");
    for (const Quad& quad : panes) for (const Vertex& v : quad) {
        const float u = std::fmod(v.position[0] / 4.0f, 32.0f), t = std::fmod((256 - v.position[1]) / 4.0f, 32.0f);
        require(u > 7 && u < 25 && t > 7 && t < 25 && v.position[2] == 5, "light stays in the window");
        require(v.color[0] > v.color[1] && v.color[1] > v.color[2], "lamplight is warm");
    }
    const auto& pane = panes[0];
    const float px = pane[1].position[0] - pane[0].position[0], py = pane[1].position[1] - pane[0].position[1], qx = pane[2].position[0] - pane[0].position[0], qy = pane[2].position[1] - pane[0].position[1];
    require((px * qy - py * qx > 0) != w.turned, "windows are not culled");
    panes.clear();
    illuminate(w, {0, {8, 24}, {8, 24}, 2, 0.0f}, 32, panes);
    require(panes.empty(), "nobody at home, no light");
    hem(wall(900, 100), {1, 1, 1}, green);
    require(green.size() > 14, "a bank gets bushes");
    for (const Quad& quad : green) for (const Vertex& v : quad) require(v.position[1] > 40 && v.position[1] < 200, "they grow at its top");
    const std::array<WallCorner, 4> floor = {WallCorner{{0, 0, 0}, {0, 0}}, WallCorner{{99, 0, 0}, {32, 0}}, WallCorner{{99, 0, 99}, {32, 32}}, WallCorner{{0, 0, 99}, {0, 32}}};
    Wall none;
    require(!wall_of(floor, {0, 1, 0}, none), "a floor is no wall");
}

void wind() {
    require(RT64::wr64WindFlag(0, 0) == 0, "what stands still is left alone");
    const uint16_t full = RT64::wr64WindFlag(1, 1);
    require(RT64::wr64WindMoves(full, 0x0D001000) && RT64::wr64WindMoves(full, 0x80900000), "scenery and models move");
    require(!RT64::wr64WindMoves(full, 0x05001000) && !RT64::wr64WindMoves(full, 0x80100000) && !RT64::wr64WindMoves(0, 0x0D001000), "nothing else does");
    float most = 0, jump = 0;
    for (double t = 0; t < 400; t += 0.05) {
        const auto a = RT64::wr64WindOffset(full, 1200, 400, -900, t, 1.6f), b = RT64::wr64WindOffset(full, 1200, 400, -900, t + 0.05, 1.6f);
        for (int i = 0; i < 3; ++i) { most = std::max(most, std::fabs(a[i])); jump = std::max(jump, std::fabs(a[i] - b[i])); }
    }
    require(most > 20 && most < 140 && jump < 14, "even the storm moves in bounds and smoothly");
    const auto last = RT64::wr64WindOffset(full, 0, 0, 0, 6283.1853071795865 - 0.001, 1), first = RT64::wr64WindOffset(full, 0, 0, 0, 6283.1853071795865 + 0.001, 1);
    for (int i = 0; i < 3; ++i) require(std::fabs(last[i] - first[i]) < 1.0f, "the clock starts over unseen");
    RT64::Wr64WindClock clock;
    clock.advance(1, 1000); clock.advance(2, 1050); clock.advance(2, 1080);
    require(std::fabs(clock.now() - 0.05) < 1e-6 && clock.before() == 0.0, "one step a picture");
    clock.advance(3, 9000);
    require(clock.now() - clock.before() < 0.11, "no jump after a break");
}
}

static void hills() {
    // A roof of two slopes: a ridge along x at height 400.
    const Point a{0, 400, 0}, b{4000, 400, 0}, c{0, 0, 900}, d{4000, 0, 900}, e{0, 0, -900}, f{4000, 0, -900};
    const std::vector<Ground> roof = {{a, c, b}, {b, c, d}, {a, b, e}, {b, f, e}};
    const Growth growth{120, 350, 60, 110, 100, 0.2f, {1, 1, 1}};
    const auto groves = overgrow(roof, growth);
    size_t quads = 0;
    float highest = 0;
    for (const Grove& grove : groves) {
        quads += grove.quads.size();
        highest = std::max(highest, grove.high[1]);
        require(grove.low[1] > growth.floor - 60.0f, "nothing grows at the foot of a hill");
    }
    require(quads > 100 && quads < 2500 && highest > 440.0f, "plants stand on the ridge");
    const auto again = overgrow(roof, growth);
    require(again.size() == groves.size() && again[0].quads.size() == groves[0].quads.size() && again[0].quads[0][0].position == groves[0].quads[0][0].position, "the same plants each time");
    require(overgrow({}, growth).empty(), "no hill, no plants");
    std::vector<Quad> around;
    surround({2000, 50, 5000}, roof, {1, 1, 1}, around);
    require(around.empty(), "no bushes beside the ground");
    surround({2000, 50, 0}, {{Point{0, 50, -2000}, Point{0, 50, 2000}, Point{4000, 50, 0}}}, {1, 1, 1}, around);
    require(!around.empty(), "bushes on level ground");
}

int main() {
    hills();
    trees(); palms(); reliefs(); wind();
    int clear = 0;
    for (int i = 0; i < 2048; ++i) { clear += !(TreeTexels[i] & 1); require(i % 64 < 46 || (TreeTexels[i] & 1), "bark is solid"); }
    require(clear > 200 && clear < 1100, "leaves are cut out");
    std::puts("scenery detail ok");
}
