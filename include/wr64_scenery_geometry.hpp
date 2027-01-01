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
    uint8_t fade = 0xFF; // Less is clear, where the model blends.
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

// Containers, cranes, fenders and rocks. Their texture is wr64_harbor_texture.hpp;
// colors are paint and light in one.
struct Row { Point start; Point step; int count; float yaw; int least, most; }; // Stacks of containers and how high they are.
Grove stow(const Row& row);
// A crane on four legs. Its boom reaches out over the water at a right angle to its rails.
struct Crane { Point foot; float yaw, reach, load; Point paint; }; // Load: how far out its container hangs.
Grove erect(const Crane& crane);
// Tires on chains along the walls of a dock, clear of anything mounted there.
std::vector<Grove> fend(const std::vector<Wall>& walls, const std::vector<Point>& taken, float water);
// Rocks along the foot of walls that stand on a beach.
std::vector<Grove> strew(const std::vector<Edge>& feet, const std::vector<Ground>& beach);

// A city at night. Its texture is wr64_city_texture.hpp. What goes to glow
// shines by itself: the colors are light and it has no picture.
struct Lamp { Point at{}, color{}, outward{}; }; // Colors up to one; without a direction it shines all around.
struct City {
    std::vector<Grove> solid, glow;
    std::vector<Grove> bright; // With the picture, but no mist of the distance dims it.
    std::vector<Grove> halo;   // Light on the walls around the lamps; the picture is a soft spot of 32 by 32 texels.
    std::vector<Grove> mist;   // Wisps over the water, see drift().
    std::vector<Lamp> lamps;
};
// Rows of windows, ledges and neon along the edges of a plain front.
void dress(const Wall& wall, Point neon, City& city);
// Round lamps along walls that stand in the water, clear of anything mounted
// there. In a passage they are white.
void hang(const std::vector<Wall>& walls, const std::vector<Point>& taken, bool passage, City& city);
// Lanterns on the posts of a railing.
void line(const std::vector<Wall>& railings, City& city);
// Single low wisps of mist on the water before some of the lamps on its walls. The
// whole picture is one wisp; it goes slowly to and fro with the wind.
void drift(uint16_t motion, City& city);
// A shaft of light that widens upward, three crossed planes. The picture of 32 by 64
// texels is soft to its sides and brightest at its lower edge.
Grove shaft(float low, float high, float foot, float top, Point color);
// A mast with a red light.
void warn(Point foot, float height, City& city);
// Towers on the far shore, in a row from one point to another. Only the sides toward the course.
struct Shore { Point from, to; int count; float deep, low, high; };
void skyline(const Shore& shore, Point course, City& city);
}
