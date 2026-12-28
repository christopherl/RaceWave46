#include "common/rt64_wr64_water_foam.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
using namespace RT64;
static void require(bool good, const char *reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); } }
using Map = Wr64WaterFoamMap;
static std::vector<uint8_t> packed(Map::PackedBytes);
// Highest value near a world position; low bits wake, high bits shore.
static int at(const Map &map, float x, float z, bool shore) {
    const auto o = map.pack(packed.data(), x, z, 0, 0);
    const int cx = int(std::floor(x / Map::CellSize)) - o[0], cz = int(std::floor(z / Map::CellSize)) - o[1];
    require(cx > 0 && cz > 0 && cx < Map::Window && cz < Map::Window, "camera is inside its window");
    const int v = packed[size_t(cz) * Map::Window + cx];
    return shore ? v >> 4 : v & 15;
}
int main(int argc, char **argv) {
    Wr64WakeSnapshot s; s.course = 1; s.count = 1; s.boats[0] = { -9000, 200, 40, true };
    Map map;
    auto step = [&](float dx) { s.boats[0].x += dx; map.advance(s, 0.05f, true, 10.0f); };
    for (int i = 0; i < 20; ++i) step(50);
    require(at(map, s.boats[0].x, 200, false) == 0, "foam never leads the hull");
    require(at(map, s.boats[0].x - 200, 200, false) >= 10, "fresh wake");
    require(at(map, s.boats[0].x - 200, 320, false) == 0, "wake stays narrow");
    const float old = s.boats[0].x - 200;
    const int before = at(map, old, 200, false);
    map.advance(s, 0.0f, true, 10.0f);
    require(at(map, old, 200, false) == before, "pause keeps the wake");
    for (int i = 0; i < 60; ++i) step(50);
    const int mid = at(map, old, 200, false);
    require(mid > 3 && mid < before, "wake is still there after three seconds");
    for (int i = 0; i < 100; ++i) step(50);
    require(at(map, old, 200, false) == 0, "wake is gone after eight seconds");
    const float from = s.boats[0].x; step(3000); step(50); step(50); step(50);
    require(at(map, from + 1500, 200, false) == 0, "a reset leaves no line");
    s.boats[0].contact = false; const float air = s.boats[0].x; for (int i = 0; i < 10; ++i) step(50);
    require(at(map, air + 250, 200, false) == 0, "no wake in the air");
    s.boats[0].x = std::nanf(""); step(0); step(0); s.boats[0].x = 0;

    require(map.wantsShore(5, 1) && !map.wantsShore(5, 1), "scenery is cut once");
    require(!map.wantsShore(6, Map::TrianglesPerFrame), "work per frame is bounded");
    map.shore({{{{ -300, -50, 500 }}, {{ 300, -50, 500 }}, {{ 0, 70, 900 }}}});
    require(at(map, 0, 700, true) >= 12 && at(map, 0, 500, true) == 0 && at(map, 0, 900, true) == 0, "foam lies at the water level");
    map.shore({{{{ -300, 50, -500 }}, {{ 300, 50, -500 }}, {{ 0, 70, -900 }}}});
    require(at(map, 0, -700, true) == 0, "dry land has no foam");
    map.advance(s, 0.05f, true, 12.0f);
    require(at(map, 0, 700, true) >= 12, "small level changes keep the shore");
    map.advance(s, 0.05f, true, 30.0f);
    require(at(map, 0, 700, true) == 0 && map.wantsShore(5, 1), "a tide cuts the shore again");
    s.course = 2; map.advance(s, 0.05f, false, 0.0f);
    require(!map.used() && !map.wantsShore(9, 1), "a new course starts clean");

    std::vector<uint8_t> ram(0x800000);
    auto put = [&](size_t a, auto v) { std::memcpy(ram.data() + a, &v, 4); };
    put(0x1982F0, 2u); const size_t b = 0x192690 + 0x1718;
    put(b + 0x90, 10.f); put(b + 0xD0, 30.f); put(b + 0x98, 5.f); put(b + 0xD8, 7.f); put(b + 0xB90, 44.f); put(b + 0xC78, 3u);
    const auto read = wr64ReadWake(ram.data(), ram.size(), 4);
    require(read.count == 2 && read.course == 4 && read.boats[1].x == 20 && read.boats[1].z == 6 && read.boats[1].speed == 44 &&
        read.boats[1].contact && !read.boats[0].contact, "boat records");
    require(wr64ReadWake(nullptr, 0, 1).count == 0 && wr64ReadWake(ram.data(), 0x190000, 1).count == 0, "short memory is rejected");
    put(0x1982F0, 900u); require(wr64ReadWake(ram.data(), ram.size(), 4).count == 0, "bad count is rejected");
    if (argc > 1) {
        std::ifstream f(std::string(argv[1]) + "/Wr64WaterParams.hlsli"); std::string t((std::istreambuf_iterator<char>(f)), {});
        require(t.find("#define WR64_FOAM_WINDOW " + std::to_string(Map::Window)) != std::string::npos, "shared window size");
    }
    std::puts("water foam checks passed");
}
