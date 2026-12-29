#include "wr64_scenery_geometry.hpp"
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
    std::vector<Quad> piles;
    moor(w, piles);
    require(!piles.empty(), "a quay gets piles");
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

int main() {
    trees(); reliefs(); wind();
    int clear = 0;
    for (int i = 0; i < 2048; ++i) { clear += !(TreeTexels[i] & 1); require(i % 64 < 46 || (TreeTexels[i] & 1), "bark is solid"); }
    require(clear > 200 && clear < 1100, "leaves are cut out");
    std::puts("scenery detail ok");
}
