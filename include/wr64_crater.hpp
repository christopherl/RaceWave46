#pragma once
#include "wr64_crater_menu.hpp"
#include "wr64_scenery_geometry.hpp"
#include "common/rt64_wr64_bats.h"

#include <array>
#include <cstdint>
#include <vector>

// A course of its own: a lagoon around a volcano, with two caves. Pure data, in
// the forms the game wants; wr64_scenery_detail.cpp puts them in the place of
// the course that lends its water, sky and rules.
namespace wr64::crater {
using scenery_geometry::Grove;
using scenery_geometry::Lamp;
using scenery_geometry::Point;

inline constexpr uint32_t Host = 4; // Drake Lake.

// A stretch of shore: a foot, the direction into the water, the way along it.
struct Wall { std::array<float, 8> values{}; };                 // x z, nx nz, tx tz, length, 0
// A triangle to ride on: a corner, its normal, the outward directions of its
// three edges and how far away the last one is, less than zero.
struct Face { std::array<float, 16> values{}; };
struct Buoy { std::array<int16_t, 4> values{}; };               // x z, type, heading in degrees

// What lies in which square of the ground: an offset into the lists for each
// one. A list ends with a zero; walls and faces count from one.
struct WallGrid { std::array<int32_t, 16> header{}; std::vector<int16_t> cells; std::vector<uint8_t> lists; };
struct FaceGrid { std::array<int32_t, 15> header{}; std::vector<uint16_t> cells; std::vector<uint16_t> lists; };

// A way through the rock beside the lap: shorter, but a bar lies across it.
struct Channel {
    int first = 0, last = 0;         // Where along the lap it leaves and comes back.
    std::vector<Point> way;          // Its middle.
    std::vector<float> run;          // How far each point lies along it.
    float wide = 0;
    int bar = 0;                     // At which point of the way.
    bool gate = false;               // A gate of rock to dive under instead of a bar to jump over.
    std::array<size_t, 2> barWalls{}; // Of the course's walls.
    // A way back to the lap before the bar, for who has failed: its four
    // corners, from the channel to the lap, first those farther from the bar.
    std::array<Point, 4> exit{};
};
struct Course {
    // Around the lap: its middle, the rock on either side of it, and the shore
    // of the volcano, which lies farther in where a channel leaves an island.
    std::vector<Point> middle, inner, outer, shore;
    std::vector<Channel> channels;
    std::vector<Wall> walls;                 // The last three belong to the ramp: its sides and its end.
    Grove arch;                              // The gate, to be seen from outside only, as the camera passes through.
    Grove lip;                               // The lower edge of the gate, as high as the water is.
    std::array<Point, 4> ramp{};             // Foot left and right, top right and left.
    std::vector<Face> faces;
    std::vector<Buoy> buoys;
    WallGrid wallGrid;
    FaceGrid faceGrid;
    std::vector<Grove> rock, lava; // The last rock is the ramp, to be seen from outside only. Lava has no picture: its colors are light.
    std::vector<Lamp> lamps;
    // What breaks open with the second lap and with the third.
    std::array<std::vector<Grove>, 2> late;
    std::array<std::vector<Lamp>, 2> lateLamps;
    // Where streams reach the water: at its first height and at its last. Steam rises there.
    struct Steam { Point high, low; int lap = 0; };
    std::vector<Steam> steams;
    // Rocks that stand in the water, each with four walls around it.
    struct Rock { Point at; float wide; size_t wall; };
    std::vector<Rock> rocks;
    // Where boulders lie loose on the outer shore, and where they strike the
    // water; the large one has two walls. One comes down there each lap; from one lap on, the large one stays.
    struct Fall { Point from, large, small; int at = 0, lap = 0, ahead = 0; size_t wall = 0; }; // It begins so many steps of the lap before it.
    std::vector<Fall> falls;
    Grove largeBody, smallBody, largeGlow, smallGlow; // Around their middles.
    std::vector<Point> roosts; // Where bats hang, in the order of the colony.
    RT64::Wr64Colony colony;
};
Course build();

// The volcano draws the water away: how high it stands after so many full laps.
constexpr int32_t tide(int32_t laps) { return laps <= 0 ? 0 : laps == 1 ? -45 : -90; }
// Waves roll through a channel toward its bar. Only on a crest is a craft high
// enough to clear it; the farther the water sinks, the better the timing has to be.
inline constexpr float BarTop = 26.0f, SurgeEvery = 4.5f, SurgeSpeed = 400.0f;
constexpr float surge_crest(int32_t laps) { return laps <= 0 ? 88.0f : laps == 1 ? 106.0f : 124.0f; }
float surge(float along, float bar, double seconds, int32_t laps); // Height of the water, in units.
// How fast its clock runs while a rider comes, so that a wave is at the bar when
// they get there at the pace they have. Close to it the wave keeps its own
// pace: who then slows down misses it.
inline constexpr float SurgeSettles = 900.0f;
// Who is this near the bar while a crest passes it is carried over, however low the water.
inline constexpr float CarryNear = 330.0f, CarryShare = 0.55f;
inline constexpr int CarrySteps = 40;
double surge_rate(double seconds, float along, float pace, float bar);
// Who has waited before the bar for more than two waves gets over more easily.
constexpr bool clears(float y, int waited = 0) { return y > BarTop - 11.0f - (waited <= 140 ? 0.0f : waited >= 240 ? 45.0f : float(waited - 140) * 0.45f); }
// The gate lets through who is under water, or, after a while of waiting, anybody.
constexpr bool dives(float y, float water) { return y < water - 19.0f; }
// Who left the ramp with some speed always goes under: so high above the water
// they are at most, so far behind the end of the ramp, with the gate that far.
constexpr float dive_line(float past, float gate) {
    const float down = (past - 60.0f) / (gate - 230.0f);
    return down <= 0.0f ? 400.0f : down >= 1.0f ? -44.0f : 230.0f - 274.0f * down * down * (3.0f - 2.0f * down);
}
inline constexpr float DiveBehind = 170.0f; // From there on they come up again.
inline constexpr float DivePace = 22.0f;    // Units a step; who is slower waits before the gate.
inline constexpr int DiveSteps = 8; // So long it stays open for who went under; they come up behind it.
inline constexpr float LipHigh = 110.0f; // How far it rises then.
// From the second lap on the volcano quakes, and each time a wave runs outward
// from it, once around the lagoon.
struct Quake { float every, high; }; // Seconds; units.
constexpr Quake quake(int32_t laps) { return laps <= 0 ? Quake{0, 0} : laps == 1 ? Quake{15.0f, 44.0f} : Quake{10.0f, 66.0f}; }
inline constexpr float QuakeFirst = 3.0f, QuakeFrom = 2700.0f, QuakeSpeed = 640.0f, QuakeLasts = 7.0f;
float quake_wave(float away, float seconds, float high); // So far from the summit, so long after the quake.
// A boulder shakes loose, falls, and either sinks or stays where it is.
inline constexpr float FallShakes = 0.8f, FallLasts = 1.1f, FallHits = FallShakes + FallLasts;
inline constexpr float LargeSize = 170.0f, SmallSize = 85.0f, LargeRests = -45.0f, Buried = -420.0f;
Point fall_place(const Point& from, const Point& to, bool stays, float seconds, float water);
constexpr float fall_high(int32_t laps) { return laps <= 0 ? 52.0f : laps == 1 ? 64.0f : 78.0f; }
inline constexpr float FallReach = 1700.0f;
float fall_wave(float away, float seconds, float high); // So far from where it struck, so long after.
// The sides of the ramp, as far as it stands out of the water.
std::array<Wall, 2> ramp_sides(const std::array<Point, 4>& ramp, float water);
// Its smoke darkens the day: the light and the air, from 0 to 255.
struct Smoke { std::array<int32_t, 3> light, air; };
constexpr Smoke smoke(int32_t laps) {
    constexpr std::array Days = {Smoke{{235, 200, 186}, {92, 42, 33}}, Smoke{{220, 170, 150}, {90, 34, 23}}, Smoke{{204, 140, 116}, {86, 27, 15}}};
    return Days[laps <= 0 ? 0 : laps == 1 ? 1 : 2];
}
}
