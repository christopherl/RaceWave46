#pragma once
#include <array>
#include <cstdint>
#include <vector>

// Models that add depth to painted scenery. Pure geometry: no game memory,
// assets or renderer state.
namespace wr64::scenery_geometry {
struct Vertex {
    std::array<int16_t, 3> position{};
    std::array<int16_t, 2> texcoord{}; // 32 units to a texel.
    std::array<uint8_t, 3> color{};
    uint16_t motion = 0; // In the wind, see rt64_wr64_wind.h.
};
using Quad = std::array<Vertex, 4>;
using Point = std::array<float, 3>;
using Ground = std::array<Point, 3>;
struct Edge { Point a, b; }; // Foot of a painted wall of trees.
struct Grove { std::vector<Quad> quads; Point low{}, high{}; };

// Broad-leaved trees in front of the painted ones, standing on the ground
// between the wall and the shore. Neighbors share a grove. Their texture is
// wr64_tree_texture.hpp: a bunch of leaves and, beside it, bark.
std::vector<Grove> plant(const std::vector<Edge>& walls, const std::vector<Ground>& ground);

// Bushes and small trees that break the bare, straight outline of a hill: close
// together along its ridges, scattered on its slopes. Same texture as the trees.
struct Growth {
    float ridge, slope; // Distance between plants there.
    float low, high;    // Size of a bush.
    float floor;        // Nothing grows below this height.
    float trees;        // Share of trees on a ridge.
    Point tint;
};
std::vector<Grove> overgrow(const std::vector<Ground>& hills, const Growth& growth);
// Low bushes around the foot of a palm, only where the ground is level with it.
void surround(Point foot, const std::vector<Ground>& ground, Point tint, std::vector<Quad>& out);

// A palm in place of the crossed pictures the game draws: a curved trunk and
// single fronds. Its texture is wr64_palm_texture.hpp.
struct Palm { Point foot{}, crown{}; float size = 0; };
// Finds the palms in the triangles of their pictures, whole ones or in parts.
std::vector<Palm> palms_of(const std::vector<Ground>& triangles);
void grow(const Palm& palm, std::vector<Quad>& out);

// One flat wall of a building or quay as the game draws it: from the lower left
// around to the upper left, seen in no particular direction.
struct WallCorner { Point position{}; std::array<float, 2> texel{}; };
struct Wall { std::array<WallCorner, 4> corners; Point outward{}; bool turned = false; };
// Finds the wall in the four corners of two triangles; none for floors and the like.
bool wall_of(const std::array<WallCorner, 4>& corners, Point outward, Wall& wall);

// A part of a painted wall that stands out of it, in texels of the picture.
// It repeats with the picture.
struct Relief {
    uint32_t texture;
    std::array<float, 2> across, up; // First and last texel. The whole width if equal.
    float depth;
};
// Raises these parts as solid models which keep their place in the picture.
// Colors hold normals, as the game lights its buildings.
void raise(const Wall& wall, const Relief& relief, float pictureHeight, std::vector<Quad>& out);
// Wooden piles along a quay with rope between them. Every other one carries a
// lantern; its panes go to glow and shine by themselves, their colors are light.
void moor(const Wall& wall, std::vector<Quad>& out, std::vector<Quad>& glow);

// Where a painted wall has a window, in texels of the picture.
struct Window {
    uint32_t texture;
    std::array<float, 2> across, up;
    int panes;
    float lit; // Share of the windows with somebody at home.
};
// Lamplight behind some of the windows; the colors are light.
void illuminate(const Wall& wall, const Window& window, float pictureHeight, std::vector<Quad>& glow);
// Bushes along the top of a bare bank. Same texture as the trees.
void hem(const Wall& wall, Point tint, std::vector<Quad>& out);
}
