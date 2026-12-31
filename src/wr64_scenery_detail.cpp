#include "wr64_scenery_detail.hpp"
#include "wr64_scenery_geometry.hpp"
#include "wr64_city_texture.hpp"
#include "wr64_harbor_texture.hpp"
#include "wr64_palm_texture.hpp"
#include "wr64_tree_texture.hpp"
#include "common/rt64_wr64_lamps.h"
#include "common/rt64_wr64_wind.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <utility>
#include <vector>

// The models are computed from the user's own ROM data each time a course
// loads. Nothing derived from the game's assets is stored or distributed.
namespace {
using namespace wr64::scenery_geometry;
constexpr uint32_t CourseNumber = 0x800D8170, SceneryBank = 0x800D45E4, SceneryBytes = 0x800DCE3C;
// Display lists of the scenery by course: near and far, solid and cut out.
constexpr std::array<uint32_t, 6> SceneryRoots = {0x800D5470, 0x800D54A0, 0x800D5530, 0x800D5560, 0x800D55F0, 0x800D5620};
constexpr uint32_t QuadsPerLoad = 11, VertexBytes = 16; // The vertex cache holds 51.
// Two halves: the renderer may still read the course before.
constexpr uint32_t ArenaBytes = 6u * 1024u * 1024u;

// Drake Lake's painted woods: eight lists of a wall and its single trees.
constexpr uint32_t DrakeBytes = 0xE870, WoodRoot = 0xE738, GroundRoot = 0xDBA0;
constexpr std::array<uint32_t, 8> WoodLists = {0xE5F0, 0xE440, 0xE2B0, 0xE118, 0xE020, 0xDED0, 0xDDC0, 0xDC08};
constexpr uint32_t WallTexture = 0x0E007000;

std::array<std::atomic_bool, 16> selected{};
struct { uint8_t* rdram = nullptr; uint32_t base = 0, half = 0, cursor = 0; } arena; // The cursor is zero until a course takes its half.

using Command = std::array<uint32_t, 2>;
uint32_t word(uint8_t* rdram, uint32_t address) { return MEM_W(0, S32(address)); }
void put(uint8_t* rdram, uint32_t& address, Command command) {
    MEM_W(0, S32(address)) = command[0];
    MEM_W(4, S32(address)) = command[1];
    address += 8;
}

struct Corner { float x, y, z, t; uint32_t vertex; };

// Parts of Sunset Bay's painted walls that stand out, see Relief.
constexpr uint32_t QuayTexture = 0x0E006400;
constexpr std::array Reliefs = {
    Relief{0x0E002000, {0, 0}, {1.0f, 6.0f}, 2.0f}, Relief{0x0E002000, {0, 0}, {17.0f, 23.0f}, 2.0f}, Relief{0x0E002000, {25.0f, 39.0f}, {0, 0}, 0.9f}, // Tower: brass rails, pillars
    Relief{0x0E003C00, {0, 0}, {29.0f, 35.0f}, 2.0f}, Relief{0x0E003C00, {28.0f, 36.0f}, {0, 0}, 1.2f}, Relief{0x0E003C00, {8.0f, 24.0f}, {25.0f, 28.5f}, 1.6f}, // Rotunda: cornices, pillars, sills
    Relief{0x0E004400, {0, 0}, {26.0f, 33.0f}, 2.2f}, Relief{0x0E004400, {0, 0}, {8.0f, 11.0f}, 1.4f}, Relief{0x0E004400, {30.0f, 34.0f}, {0, 0}, 1.0f}, // Hotel: balconies, window frames
    Relief{0x0E008C00, {0, 0}, {1.0f, 3.0f}, 1.2f}, Relief{0x0E008C00, {0, 0}, {17.0f, 19.0f}, 1.2f}, // Rows of roof tiles
    Relief{0x0E002800, {0, 0}, {0.0f, 3.0f}, 2.0f}, Relief{0x0E002800, {0, 0}, {10.0f, 13.0f}, 1.6f}, // Kiosks
    Relief{0x0E000000, {5.0f, 9.0f}, {0, 0}, 1.4f}, // Steel wall: ribs
    Relief{QuayTexture, {0, 0}, {-0.5f, 7.5f}, 2.6f}, // Quay: courses of stone that reach farther
};
constexpr uint32_t BankTexture = 0x0E006C00; // Earth with grass on top.
// Calls triangle(texture, corners) for each one of a list in the bank.
template<class F> bool walk(uint8_t* rdram, uint32_t bank, uint32_t bankBytes, uint32_t offset, F&& triangle, uint32_t* state = nullptr, uint32_t depth = 0) {
    std::array<Corner, 51> cache{};
    uint32_t own = 0;
    uint32_t& texture = state ? *state : own;
    for (uint32_t i = 0; i < 4096; ++i, offset += 8) {
        if ((offset & 7) || offset + 8 > bankBytes) return false;
        const Command c{word(rdram, bank + offset), word(rdram, bank + offset + 4)};
        const uint32_t opcode = c[0] >> 24;
        if (opcode == 0xB8) return true;
        if (opcode == 0xFD) texture = c[1];
        else if (opcode == 0x06) {
            if (depth > 4 || (c[1] >> 24) != 0x0D || !walk(rdram, bank, bankBytes, c[1] & 0xFFFFFF, triangle, &texture, depth + 1)) return false;
            if ((c[0] >> 16) & 0xFF) return true;
        } else if (opcode == 0x04) {
            const uint32_t count = (c[0] >> 9) & 0x7F, first = ((c[0] >> 16) & 0xFF) / 5, source = c[1] & 0xFFFFFF;
            if ((c[1] >> 24) != 0x0D || (source & 7) || first + count > cache.size() || source + count * VertexBytes > bankBytes) return false;
            for (uint32_t v = 0; v < count; ++v) {
                const uint32_t at = bank + source + v * VertexBytes, a = word(rdram, at), b = word(rdram, at + 4), c2 = word(rdram, at + 8);
                cache[first + v] = {float(int16_t(a >> 16)), float(int16_t(a)), float(int16_t(b >> 16)), float(int16_t(c2)), at};
            }
        } else {
            const auto draw = [&](uint32_t a, uint32_t b, uint32_t d) {
                a = (a & 0xFF) / 5; b = (b & 0xFF) / 5; d = (d & 0xFF) / 5;
                if (a >= cache.size() || b >= cache.size() || d >= cache.size()) return false;
                triangle(texture, std::array<Corner, 3>{cache[a], cache[b], cache[d]});
                return true;
            };
            if (opcode == 0xBF && !draw(c[1] >> 16, c[1] >> 8, c[1])) return false;
            if (opcode == 0xB5 && (!draw(c[1] >> 24, c[1] >> 16, c[1] >> 8) || !draw(c[1] >> 24, c[1] >> 8, c[1]))) return false;
            if (opcode == 0xB1 && (!draw(c[0] >> 16, c[0] >> 8, c[0]) || !draw(c[1] >> 16, c[1] >> 8, c[1]))) return false;
        }
    }
    return false;
}

void writeVertex(uint8_t* rdram, uint32_t& address, const Vertex& v, uint8_t alpha = 0xFF) {
    const auto pair = [](int a, int b) { return (uint32_t(uint16_t(a)) << 16) | uint16_t(b); };
    put(rdram, address, {pair(v.position[0], v.position[1]), pair(v.position[2], int16_t(v.motion))});
    put(rdram, address, {pair(v.texcoord[0], v.texcoord[1]),
        (uint32_t(v.color[0]) << 24) | (uint32_t(v.color[1]) << 16) | (uint32_t(v.color[2]) << 8) | alpha});
}
uint32_t loadCommand(uint32_t vertices) { return 0x04000000u | (vertices << 9) | (vertices * VertexBytes - 1); }

bool ready(uint8_t* rdram) {
    if (arena.rdram == rdram) return arena.base != 0;
    arena = {rdram, 0, 0, 0};
    auto* memory = static_cast<uint8_t*>(recomp::alloc(rdram, ArenaBytes));
    if (memory) arena.base = 0x80000000u + ((uint32_t(memory - rdram) + 15) & ~15u);
    return memory != nullptr;
}

// Room in the half of the course that loads; none if it is full.
uint32_t room(uint8_t* rdram, size_t bytes) {
    constexpr uint32_t Half = ArenaBytes / 2 - 16;
    if (bytes > Half || !ready(rdram)) return 0;
    if (arena.cursor == 0) {
        arena.half ^= 1;
        arena.cursor = arena.base + arena.half * Half;
    }
    return arena.cursor + bytes <= arena.base + (arena.half + 1) * Half ? arena.cursor : 0;
}

// Writes a display list of its own that is skipped while out of sight.
size_t modelBytes(size_t quads) { return 8 * VertexBytes + 32 + quads * (4 * VertexBytes + 8) + (quads / QuadsPerLoad + 1) * 8; }
uint32_t model(uint8_t* rdram, uint32_t& cursor, const std::vector<Quad>& quads, uint8_t alpha = 0xFF) {
    std::array<int16_t, 3> low = {32767, 32767, 32767}, high = {-32768, -32768, -32768};
    for (const Quad& quad : quads) for (const Vertex& v : quad) for (uint32_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], v.position[axis]);
        high[axis] = std::max(high[axis], v.position[axis]);
    }
    const uint32_t box = cursor;
    for (uint32_t i = 0; i < 8; ++i) {
        Vertex v;
        for (uint32_t axis = 0; axis < 3; ++axis) v.position[axis] = (i >> axis & 1) ? high[axis] : low[axis];
        writeVertex(rdram, cursor, v);
    }
    const uint32_t vertices = cursor;
    for (const Quad& quad : quads) for (const Vertex& v : quad) writeVertex(rdram, cursor, v, alpha);
    const uint32_t list = cursor;
    put(rdram, cursor, {loadCommand(8), box});
    put(rdram, cursor, {0xBE575200u, 0x140u}); // Ends here when the box is out of sight.
    for (uint32_t first = 0; first < quads.size(); first += QuadsPerLoad) {
        const uint32_t count = std::min<uint32_t>(QuadsPerLoad, uint32_t(quads.size()) - first);
        put(rdram, cursor, {loadCommand(count * 4), vertices + first * 4 * VertexBytes});
        for (uint32_t q = 0; q < count; ++q) {
            const uint32_t v = q * 20;
            put(rdram, cursor, {0xB5000000u, (v << 24) | ((v + 5) << 16) | ((v + 10) << 8) | (v + 15)});
        }
    }
    put(rdram, cursor, {0xB8000000u, 0});
    return list;
}

// Own leaves and bark, set up as the game does its textures.
uint32_t writePicture(uint8_t* rdram, uint32_t& cursor, const std::array<uint16_t, 2048>& texels = TreeTexels) {
    const uint32_t picture = cursor;
    for (size_t i = 0; i < texels.size(); i += 4)
        put(rdram, cursor, {(uint32_t(texels[i]) << 16) | texels[i + 1], (uint32_t(texels[i + 2]) << 16) | texels[i + 3]});
    return picture;
}
void usePicture(uint8_t* rdram, uint32_t& cursor, uint32_t picture) {
    for (Command c : {Command{0xBB000001u, 0xFFFFFFFFu}, Command{0xE7000000u, 0}, Command{0xFC127FFFu, 0xFFFFF238u}, Command{0xE8000000u, 0},
        Command{0xF5102000u, 0x00094260u}, Command{0xF2000000u, 0x000FC07Cu}, Command{0xFD100000u, picture}, Command{0xE8000000u, 0},
        Command{0xF5100000u, 0x07000000u}, Command{0xE6000000u, 0}, Command{0xF3000000u, 0x077FF080u}}) put(rdram, cursor, c);
}

// Leads a list of the game to one beyond the memory the game knows.
void lead(uint8_t* rdram, uint32_t from, uint32_t to) {
    put(rdram, from, {0x00525464u, 0x10000064u}); // gEXEnable
    put(rdram, from, {0x6400002Cu, 1});           // gEXSetRDRAMExtended(true)
    put(rdram, from, {0x06000000u, to});
    put(rdram, from, {0x6400002Cu, 0});
    put(rdram, from, {0xB8000000u, 0});
}

// The wall two triangles of the game make up, if they do.
bool wall_from(uint8_t* rdram, const std::array<Corner, 3>& a, const std::array<Corner, 3>& b, Wall& wall) {
    if (a[0].vertex != b[0].vertex || a[2].vertex != b[1].vertex) return false;
    std::array<WallCorner, 4> corners;
    Point outward{};
    const std::array<Corner, 4> around = {a[0], a[1], a[2], b[2]};
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t texel = word(rdram, around[k].vertex + 8), normal = word(rdram, around[k].vertex + 12);
        corners[k] = {{around[k].x, around[k].y, around[k].z}, {float(int16_t(texel >> 16)) / 32.0f, float(int16_t(texel)) / 32.0f}};
        for (uint32_t axis = 0; axis < 3; ++axis) outward[axis] += float(int8_t(normal >> (24 - axis * 8)));
    }
    return wall_of(corners, outward, wall);
}

// Hills with nothing but a picture of green on them.
struct Hill { uint32_t course, texture; Growth growth; };
constexpr std::array Hills = {
    Hill{0, 0x0D0175B0, {100, 300, 62, 118, 90, 0.16f, {0.78f, 1.38f, 0.95f}}}, Hill{0, 0x0D0185B0, {85, 230, 40, 78, 90, 0.0f, {0.78f, 1.38f, 0.95f}}},
    Hill{1, 0x0E013000, {115, 340, 80, 150, 210, 0.22f, {1.50f, 1.75f, 0.62f}}},
    Hill{4, 0x0E001800, {95, 420, 48, 92, 70, 0.05f, {1.0f, 1.0f, 0.9f}}}, Hill{4, 0x0E000800, {120, 100000, 40, 80, 90, 0.0f, {1.0f, 1.0f, 0.9f}}},
};
std::vector<Grove> wild(uint8_t* rdram, uint32_t course, uint32_t bank) {
    std::vector<Grove> all;
    const uint32_t bytes = word(rdram, SceneryBytes + course * 4);
    if (bytes < 8 || bytes > 0x40000u) return all;
    for (const Hill& hill : Hills) {
        if (hill.course != course) continue;
        std::vector<Ground> ground;
        std::vector<uint32_t> done;
        for (uint32_t table : SceneryRoots) {
            const uint32_t root = word(rdram, table + course * 4);
            if ((root >> 24) != 0x0D || std::find(done.begin(), done.end(), root) != done.end()) continue;
            done.push_back(root);
            if (!walk(rdram, bank, bytes, root & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
                if (texture == hill.texture) ground.push_back({Point{t[0].x, t[0].y, t[0].z}, Point{t[1].x, t[1].y, t[1].z}, Point{t[2].x, t[2].y, t[2].z}});
            })) return {};
        }
        for (Grove& grove : overgrow(ground, hill.growth)) all.push_back(std::move(grove));
    }
    return all;
}

void drakeLake(uint8_t* rdram, uint32_t bank) {
    // Any other bank, such as the reduced one for two players, stays native.
    for (uint32_t i = 0; i < WoodLists.size(); ++i)
        if (word(rdram, bank + WoodRoot + i * 8) != 0x06000000u || word(rdram, bank + WoodRoot + i * 8 + 4) != (0x0D000000u | WoodLists[i])) return;
    if (word(rdram, bank + WoodRoot + 64) != 0xB8000000u) return;

    std::vector<Edge> walls;
    std::vector<Ground> ground;
    if (!walk(rdram, bank, DrakeBytes, WoodRoot, [&](uint32_t texture, const std::array<Corner, 3>& t) {
        // Its mirror image for the water lies below zero.
        if (texture != WallTexture || std::max({t[0].y, t[1].y, t[2].y}) < 200.0f) return;
        const float foot = std::min({t[0].y, t[1].y, t[2].y}) + 200.0f;
        std::vector<Point> low;
        for (const Corner& c : t) if (c.y < foot) low.push_back({c.x, c.y, c.z});
        if (low.size() == 2) walls.push_back({low[0], low[1]});
    }) || !walk(rdram, bank, DrakeBytes, GroundRoot, [&](uint32_t, const std::array<Corner, 3>& t) {
        ground.push_back({Point{t[0].x, t[0].y, t[0].z}, Point{t[1].x, t[1].y, t[1].z}, Point{t[2].x, t[2].y, t[2].z}});
    })) return;

    std::vector<Grove> groves = plant(walls, ground);
    if (groves.empty()) return;
    for (Grove& grove : wild(rdram, 4, bank)) groves.push_back(std::move(grove));
    size_t bytes = 4096 + TreeTexels.size() * 2;
    for (const Grove& grove : groves) bytes += modelBytes(grove.quads.size());
    uint32_t cursor = room(rdram, bytes);
    if (!cursor) return;

    std::vector<uint32_t> lists;
    for (const Grove& grove : groves) lists.push_back(model(rdram, cursor, grove.quads));
    const uint32_t picture = writePicture(rdram, cursor);

    // The painted woods stay behind the new trees and close the gaps.
    const uint32_t root = cursor;
    for (uint32_t list : WoodLists) put(rdram, cursor, {0x06000000u, 0x0D000000u | list});
    usePicture(rdram, cursor, picture);
    for (uint32_t list : lists) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xB8000000u, 0});

    lead(rdram, bank + WoodRoot, root);
    arena.cursor = cursor;
}

// Sunset Bay: what its walls only show in paint is raised out of them. Each list
// is copied with the models right after the wall they belong to, so that they
// take its texture and light.
void sunsetBay(uint8_t* rdram, uint32_t bank) {
    constexpr uint32_t Bytes = 0x18DE0, Root = 0x18D80;
    std::vector<uint32_t> offsets;
    for (uint32_t at = Root;; at += 8) {
        if (at + 8 > Bytes) return;
        const uint32_t w0 = word(rdram, bank + at), w1 = word(rdram, bank + at + 4);
        if (w0 == 0xB8000000u) break;
        if (w0 != 0x06000000u || (w1 >> 24) != 0x0D || (w1 & 7) || (w1 & 0xFFFFFF) + 8 > Bytes) return;
        offsets.push_back(w1 & 0xFFFFFF);
    }
    if (offsets.size() < 5) return; // No room for the way out.

    struct Loaded { WallCorner corner; Point normal; };
    struct Insert { size_t after; std::vector<Command> loads; std::vector<Quad> quads; };
    struct List { std::vector<Command> commands; std::vector<Insert> inserts; };
    std::vector<List> lists;
    std::vector<std::vector<Quad>> moorings, lights;
    size_t bytes = 8192 + TreeTexels.size() * 2;
    for (uint32_t offset : offsets) {
        List list;
        std::vector<Quad> raised, moored, glow;
        std::array<Loaded, 51> cache{};
        std::vector<Command> loads;
        uint32_t texture = 0;
        float height = 32.0f;
        std::array<uint32_t, 3> last{};
        bool pair = false;
        const auto flush = [&] {
            if (raised.empty()) return;
            bytes += modelBytes(raised.size()) + 8 * (loads.size() + 1);
            list.inserts.push_back({list.commands.size(), loads, std::move(raised)});
            raised.clear();
        };
        for (;; offset += 8) {
            if (offset + 8 > Bytes || list.commands.size() > 4096) return;
            const Command c{word(rdram, bank + offset), word(rdram, bank + offset + 4)};
            const uint32_t opcode = c[0] >> 24;
            const auto draw = [&](uint32_t x, uint32_t y, uint32_t z) {
                const std::array<uint32_t, 3> t = {(x & 0xFF) / 5, (y & 0xFF) / 5, (z & 0xFF) / 5};
                if (*std::max_element(t.begin(), t.end()) >= cache.size()) return false;
                // Walls are two triangles that share their first and an edge.
                Wall wall;
                if (pair && t[0] == last[0] && t[1] == last[2]) {
                    Point outward{};
                    std::array<WallCorner, 4> corners;
                    const std::array<uint32_t, 4> around = {last[0], last[1], last[2], t[2]};
                    for (uint32_t i = 0; i < 4; ++i) {
                        corners[i] = cache[around[i]].corner;
                        for (uint32_t axis = 0; axis < 3; ++axis) outward[axis] += cache[around[i]].normal[axis];
                    }
                    if (wall_of(corners, outward, wall)) {
                        for (const Relief& relief : Reliefs) if (relief.texture == texture) raise(wall, relief, height, raised);
                        if (texture == QuayTexture) moor(wall, moored, glow);
                    }
                    pair = false;
                } else pair = true;
                last = t;
                return true;
            };
            if (opcode == 0xB8) { flush(); break; }
            if (opcode == 0x06) return;
            if (opcode == 0x04) {
                const uint32_t count = (c[0] >> 9) & 0x7F, first = ((c[0] >> 16) & 0xFF) / 5, source = c[1] & 0xFFFFFF;
                if ((c[1] >> 24) != 0x0D || (source & 7) || first + count > cache.size() || source + count * VertexBytes > Bytes) return;
                if (first == 0) loads.clear();
                loads.push_back(c);
                pair = false;
                for (uint32_t v = 0; v < count; ++v) {
                    const uint32_t at = bank + source + v * VertexBytes;
                    const uint32_t a = word(rdram, at), b = word(rdram, at + 4), t = word(rdram, at + 8), n = word(rdram, at + 12);
                    cache[first + v] = {{{float(int16_t(a >> 16)), float(int16_t(a)), float(int16_t(b >> 16))}, {float(int16_t(t >> 16)) / 32.0f, float(int16_t(t)) / 32.0f}},
                        {float(int8_t(n >> 24)), float(int8_t(n >> 16)), float(int8_t(n >> 8))}};
                }
            } else if (opcode == 0xBF) { if (!draw(c[1] >> 16, c[1] >> 8, c[1])) return; }
            else if (opcode == 0xB5) { if (!draw(c[1] >> 24, c[1] >> 16, c[1] >> 8) || !draw(c[1] >> 24, c[1] >> 8, c[1])) return; }
            else if (opcode == 0xB1) { if (!draw(c[0] >> 16, c[0] >> 8, c[0]) || !draw(c[1] >> 16, c[1] >> 8, c[1])) return; }
            else {
                flush(); // The texture may change now.
                pair = false;
                if (opcode == 0xFD) texture = c[1];
                if (opcode == 0xF2) height = float(((c[1] & 0xFFF) >> 2) + 1);
            }
            list.commands.push_back(c);
        }
        bytes += (list.commands.size() + 2) * 8;
        lists.push_back(std::move(list));
        for (auto [quads, all] : {std::pair{&moored, &moorings}, std::pair{&glow, &lights}})
            if (!quads->empty()) { bytes += modelBytes(quads->size()) + 8; all->push_back(std::move(*quads)); }
    }
    uint32_t cursor = room(rdram, bytes);
    if (!cursor) return;
    std::vector<uint32_t> entries, piles, lamps;
    for (const List& list : lists) {
        std::vector<uint32_t> models;
        for (const Insert& insert : list.inserts) models.push_back(model(rdram, cursor, insert.quads));
        entries.push_back(cursor);
        size_t next = 0;
        for (size_t i = 0; i <= list.commands.size(); ++i) {
            while (next < list.inserts.size() && list.inserts[next].after == i) {
                put(rdram, cursor, {0x06000000u, models[next]});
                for (Command c : list.inserts[next].loads) put(rdram, cursor, c); // Triangles may follow that still use them.
                ++next;
            }
            if (i < list.commands.size()) put(rdram, cursor, list.commands[i]);
        }
        put(rdram, cursor, {0xB8000000u, 0});
    }
    for (const auto& quads : moorings) piles.push_back(model(rdram, cursor, quads));
    for (const auto& quads : lights) lamps.push_back(model(rdram, cursor, quads));
    const uint32_t picture = writePicture(rdram, cursor), root = cursor;
    for (uint32_t entry : entries) put(rdram, cursor, {0x06000000u, entry});
    if (!piles.empty()) {
        put(rdram, cursor, {0xB7000000u, 0x00020000u}); // Light, as the walls have it.
        usePicture(rdram, cursor, picture);
        for (uint32_t pile : piles) put(rdram, cursor, {0x06000000u, pile});
    }
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB6000000u, 0x00020000u}); // The rest brings its own light.
    if (!lamps.empty()) {
        put(rdram, cursor, {0xE7000000u, 0});
        put(rdram, cursor, {0xFCEFFFFFu, 0xFFFE793Cu}); // Nothing but the color of the corners; so written, it is a lamp to the shader.
        for (uint32_t lamp : lamps) put(rdram, cursor, {0x06000000u, lamp});
    }
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB7000000u, 0x00020000u});
    put(rdram, cursor, {0xB8000000u, 0});
    lead(rdram, bank + Root, root);
    arena.cursor = cursor;
}

// Port Blue at work: a loaded ship, cranes above it and the basin, stacks on land
// behind the walls and tires along them.
void portBlue(uint8_t* rdram, uint32_t bank) {
    constexpr uint32_t Course = 5, WallTexture = 0x0D001800, WingTexture = 0x0E006000;
    const uint32_t bytes = word(rdram, SceneryBytes + Course * 4), table = word(rdram, SceneryRoots[0] + Course * 4), root = table & 0xFFFFFF;
    if (bytes < 8 || bytes > 0x40000u || (table >> 24) != 0x0D) return;
    std::vector<std::array<Corner, 3>> steel;
    std::vector<Point> taken;
    for (uint32_t roots : {SceneryRoots[0], SceneryRoots[1]}) {
        if (!walk(rdram, bank, bytes, word(rdram, roots + Course * 4) & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
            if (texture == WallTexture || texture == WingTexture) steel.push_back(t);
            // Signs, and whatever else is mounted low on a wall.
            else if (std::min({t[0].y, t[1].y, t[2].y}) > 0.0f && std::max({t[0].y, t[1].y, t[2].y}) < 400.0f)
                for (const Corner& c : t) taken.push_back({c.x, c.y, c.z});
        })) return;
    }
    std::vector<Command> commands;
    for (uint32_t at = root;; at += 8) {
        if (at + 8 > bytes || commands.size() > 64) return;
        const Command c{word(rdram, bank + at), word(rdram, bank + at + 4)};
        if (c[0] == 0xB8000000u) break;
        commands.push_back(c);
    }
    if (commands.size() < 4) return; // No room for the way out.

    std::vector<Wall> walls;
    for (size_t i = 0; i + 1 < steel.size(); ++i) {
        Wall wall;
        if (!wall_from(rdram, steel[i], steel[i + 1], wall)) continue;
        walls.push_back(wall);
        ++i;
    }
    std::vector<Grove> groves = fend(walls, taken, 0.0f);
    constexpr float Deck = 590.0f, Quarter = 1.5707963f;
    for (float x : {-3835.0f, -3725.0f, -2075.0f, -1965.0f})
        for (int bay = 0; bay < 2; ++bay) groves.push_back(stow({{x, Deck, -2420.0f + 3190.0f * float(bay)}, {0, 0, 530.0f}, 6, Quarter, 2, 4}));
    groves.push_back(stow({{-2900.0f, Deck, -2420.0f}, {0, 0, 530.0f}, 12, Quarter, 3, 4}));
    for (float x : {5390.0f, 5505.0f}) for (float z : {-3850.0f, -1150.0f}) groves.push_back(stow({{x, Deck, z}, {0, 0, 545.0f}, z < -2000.0f ? 4 : 2, Quarter, 1, 3}));
    for (float z : {1310.0f, 1420.0f}) groves.push_back(stow({{2950.0f, Deck, z}, {560.0f, 0, 0}, 2, 0.0f, 1, 2}));
    for (float x : {-860.0f, -740.0f}) for (float z : {-3350.0f, -1050.0f}) groves.push_back(stow({{x, Deck, z}, {0, 0, 545.0f}, 2, Quarter, 1, 3}));
    groves.push_back(erect({{-720.0f, Deck, -1900.0f}, 2 * Quarter, 3900.0f, 3480.0f, {0.20f, 0.36f, 0.56f}}));
    groves.push_back(erect({{5560.0f, Deck, -1700.0f}, 2 * Quarter, 1900.0f, 1250.0f, {0.78f, 0.52f, 0.14f}}));

    size_t needed = 4096 + HarborTexels.size() * 2 + commands.size() * 8;
    for (const Grove& grove : groves) needed += modelBytes(grove.quads.size()) + 8;
    uint32_t cursor = room(rdram, needed);
    if (!cursor) return;
    std::vector<uint32_t> lists;
    for (const Grove& grove : groves) lists.push_back(model(rdram, cursor, grove.quads));
    const uint32_t picture = writePicture(rdram, cursor, HarborTexels), start = cursor;
    for (Command c : commands) put(rdram, cursor, c);
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB6000000u, 0x00020000u}); // The models bring their own light.
    usePicture(rdram, cursor, picture);
    for (uint32_t list : lists) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB7000000u, 0x00020000u});
    put(rdram, cursor, {0xB8000000u, 0});
    lead(rdram, bank + root, start);
    arena.cursor = cursor;
}

// Twilight City: windows, neon and lamps on its towers, walls, tunnel and bridges,
// more of the city beyond, and softer edges for its searchlights.
constexpr uint32_t BeamTexture = 0x0E00C000, BulbTexture = 0x0E00D000;
// Takes what shows a picture out of a list that walk() has found sound.
void clear_of(uint8_t* rdram, uint32_t bank, uint32_t offset, uint32_t& texture, uint32_t picture) {
    for (uint32_t at = bank + offset; word(rdram, at) != 0xB8000000u; at += 8) {
        const uint32_t opcode = word(rdram, at) >> 24;
        if (opcode == 0xFD) texture = word(rdram, at + 4);
        if (texture == picture && (opcode == 0xBF || opcode == 0xB5 || opcode == 0xB1)) { uint32_t here = at; put(rdram, here, {0, 0}); }
    }
}

// The game's beams are flat strips with hard edges. They get a picture that fades
// to its sides, laid across each strip. Only once their list leads to extended memory.
uint32_t soften(uint8_t* rdram, uint32_t bank, uint32_t bytes, const std::vector<uint32_t>& lists) {
    uint32_t cursor = room(rdram, 32 * 64 * 2 + 16);
    if (!cursor) return 0;
    const uint32_t picture = cursor;
    for (uint32_t y = 0; y < 64; ++y) for (uint32_t x = 0; x < 32; x += 2) {
        const auto texel = [&](uint32_t column) {
            const float across = (float(column) - 15.5f) / 7.2f, along = (float(y) + 0.5f) / 64.0f;
            return 0xFF00u | uint32_t(std::lround(150.0f * (std::exp(-across * across) - 0.0098f) * std::pow(along, 1.5f)));
        };
        const uint32_t pair = (texel(x) << 16) | texel(x + 1);
        MEM_W(0, S32(cursor)) = pair;
        cursor += 4;
    }
    arena.cursor = (cursor + 15) & ~15u;
    std::vector<std::array<Corner, 3>> triangles;
    for (uint32_t list : lists) walk(rdram, bank, bytes, list, [&](uint32_t texture, const std::array<Corner, 3>& t) { if (texture == BeamTexture) triangles.push_back(t); });
    for (size_t i = 0; i + 1 < triangles.size(); i += 2) {
        std::vector<Corner> corners(triangles[i].begin(), triangles[i].end());
        for (const Corner& c : triangles[i + 1])
            if (std::none_of(corners.begin(), corners.end(), [&](const Corner& other) { return other.vertex == c.vertex; })) corners.push_back(c);
        if (corners.size() != 4) { --i; continue; } // Not the other half of it.
        std::sort(corners.begin(), corners.end(), [](const Corner& a, const Corner& b) { return a.t > b.t; });
        const float x = corners[1].x - corners[0].x, y = corners[1].y - corners[0].y, z = corners[1].z - corners[0].z;
        const bool curtain = x * x + y * y + z * z > 330.0f * 330.0f; // A fan of light, wide and faint.
        const bool same = x * (corners[3].x - corners[2].x) + y * (corners[3].y - corners[2].y) + z * (corners[3].z - corners[2].z) > 0.0f;
        const int16_t left = curtain ? 90 : 12, right = curtain ? 934 : 1012;
        const std::array<int16_t, 4> across = {left, right, same ? left : right, same ? right : left};
        for (size_t k = 0; k < 4; ++k) {
            MEM_H(8, S32(corners[k].vertex)) = across[k];
            if (curtain) MEM_H(10, S32(corners[k].vertex)) = int16_t(corners[k].t * 0.62f);
        }
    }
    for (uint32_t list : lists) for (uint32_t at = bank + list; word(rdram, at) != 0xB8000000u; at += 8)
        if ((word(rdram, at) >> 24) == 0xFD && word(rdram, at + 4) == BeamTexture) MEM_W(4, S32(at)) = picture;
    return picture;
}

// The light columns of the buoys, funnels of four hard sides, belong to a bank that
// stays through all courses: what stood there returns with the next one.
struct Column { uint32_t list; std::array<uint32_t, 10> before; };
std::vector<Column> columns;
void restoreColumns(uint8_t* rdram) {
    for (const Column& column : columns) for (int i = 0; i < 10; ++i) MEM_W(i * 4, S32(column.list)) = S32(column.before[size_t(i)]);
    columns.clear();
}
void softenColumns(uint8_t* rdram, uint32_t picture) {
    constexpr uint32_t CommonBank = 0x80151984, CommonBytes = 0x6FB70;
    constexpr std::array<std::array<uint32_t, 2>, 2> Known = {{{0x2BED8, 0x2BFE8}, {0x2C728, 0x2C838}}}; // List and corners.
    const uint32_t common = word(rdram, CommonBank) | 0x80000000u;
    if (!picture || (common & 7) || common > 0x80800000u - CommonBytes) return;
    for (const auto& [list, corners] : Known) {
        const uint32_t at = common + list;
        if (word(rdram, at) != 0xE8000000u || word(rdram, at + 64) != 0x0400107Fu || word(rdram, at + 68) != (0x01000000u | corners)) continue;
        const uint32_t paint = word(rdram, common + corners + 12);
        const Grove grove = shaft(-150, 560, 85, 185, {float(paint >> 24) / 255.0f, float((paint >> 16) & 0xFF) / 255.0f, float((paint >> 8) & 0xFF) / 255.0f});
        uint32_t cursor = room(rdram, modelBytes(grove.quads.size()) + 128);
        if (!cursor) return;
        const uint32_t planes = model(rdram, cursor, grove.quads), start = cursor;
        for (Command c : {Command{0xE7000000u, 0}, Command{0xFD700000u, picture}, Command{0xF5700000u, 0x07098050u}, Command{0xE6000000u, 0},
            Command{0xF3000000u, 0x077FF100u}, Command{0xE7000000u, 0}, Command{0xF5701000u, 0x00098050u}, Command{0xF2000000u, 0x0007C0FCu},
            Command{0x06000000u, planes}, Command{0xE7000000u, 0}, Command{0xB8000000u, 0}}) put(rdram, cursor, c);
        Column column{at, {}};
        for (uint32_t i = 0; i < 10; ++i) column.before[i] = word(rdram, at + i * 4);
        columns.push_back(column);
        lead(rdram, at, start);
        arena.cursor = cursor;
    }
}

// Light on the walls around the lamps, drawn after what the list at an address leads to.
void halos(uint8_t* rdram, uint32_t from, const City& city) {
    size_t needed = 32 * 32 * 2 + 64 * 32 * 2 + 1536;
    for (const auto* groves : {&city.halo, &city.mist}) for (const Grove& grove : *groves) needed += modelBytes(grove.quads.size()) + 8;
    uint32_t cursor = city.halo.empty() ? 0 : room(rdram, needed);
    if (!cursor) return;
    std::vector<uint32_t> lists, wisps;
    for (const Grove& grove : city.halo) lists.push_back(model(rdram, cursor, grove.quads));
    for (const Grove& grove : city.mist) wisps.push_back(model(rdram, cursor, grove.quads));
    // Smooth noise, torn toward the edges of the picture.
    const auto noise = [](float x, float y) {
        const auto at = [](int i, int k) { uint32_t h = uint32_t(i) * 374761393u + uint32_t(k) * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return float((h ^ (h >> 16)) & 0xFFFF) / 65535.0f; };
        const float fx = std::floor(x), fy = std::floor(y);
        float u = x - fx, v = y - fy; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
        const int i = int(fx), k = int(fy);
        return (at(i, k) * (1 - u) + at(i + 1, k) * u) * (1 - v) + (at(i, k + 1) * (1 - u) + at(i + 1, k + 1) * u) * v;
    };
    const uint32_t veil = cursor;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 64; x += 2) {
        const auto texel = [&](int column) {
            const float across = std::abs(float(column) - 31.5f) / 31.0f, up = 1.0f - (float(y) + 0.5f) / 32.0f; // From the water.
            const float torn = 0.6f * noise(float(column) * 0.13f + 7.0f, float(y) * 0.26f) + 0.4f * noise(float(column) * 0.31f, float(y) * 0.55f + 9.0f);
            const float body = std::max(1.0f - across * across, 0.0f) * std::clamp(up * 5.0f, 0.0f, 1.0f) * std::pow(std::max(1.0f - up, 0.0f), 1.3f);
            return 0xFF00u | uint32_t(std::lround(205.0f * std::clamp(body * (0.30f + 2.0f * torn) - 0.10f, 0.0f, 1.0f)));
        };
        MEM_W(0, S32(cursor)) = int32_t((texel(x) << 16) | texel(x + 1));
        cursor += 4;
    }
    const uint32_t picture = cursor;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; x += 2) {
        const auto texel = [&](int column) {
            const float away = std::hypot(float(column) - 15.5f, float(y) - 15.5f) / 15.0f, near_ = std::max(1.0f - away, 0.0f);
            return 0xFF00u | uint32_t(std::lround(205.0f * near_ * near_ * (0.35f + 0.65f * near_)));
        };
        MEM_W(0, S32(cursor)) = int32_t((texel(x) << 16) | texel(x + 1));
        cursor += 4;
    }
    const uint32_t start = cursor;
    put(rdram, cursor, {0x06000000u, word(rdram, from + 20)});
    for (Command c : {Command{0xBB000001u, 0xFFFFFFFFu}, Command{0xE7000000u, 0}, Command{0xFC127E24u, 0xFFFFF3F9u}, Command{0xFD700000u, picture},
        Command{0xF5700000u, 0x07094250u}, Command{0xE6000000u, 0}, Command{0xF3000000u, 0x073FF100u}, Command{0xE7000000u, 0},
        Command{0xF5701000u, 0x00094250u}, Command{0xF2000000u, 0x0007C07Cu}}) put(rdram, cursor, c);
    for (uint32_t list : lists) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB8000000u, 0});
    lead(rdram, from, start);

    // The wisps get a list of their own, in the state of the game's light columns.
    // World coordinates: a matrix that changes nothing.
    cursor = (cursor + 63) & ~63u;
    const uint32_t matrix = cursor;
    for (int i = 0; i < 16; ++i) MEM_W(i * 4, S32(matrix)) = i == 0 || i == 5 ? 0x00010000 : i == 2 || i == 7 ? 0x00000001 : 0;
    cursor += 64;
    const uint32_t mist = cursor;
    for (Command c : {Command{0x01060040u, matrix}, Command{0xB6000000u, 0x000F3001u}, Command{0xB7000000u, 0x00002205u}, Command{0xBB000001u, 0xFFFFFFFFu},
        Command{0xE7000000u, 0}, Command{0xBA001402u, 0}, Command{0xFC127E24u, 0xFFFFF3F9u}, Command{0xB900031Du, 0x005049D8u},
        Command{0xFD700000u, veil}, Command{0xF5700000u, 0x07094260u}, Command{0xE6000000u, 0}, Command{0xF3000000u, 0x077FF080u},
        Command{0xE7000000u, 0}, Command{0xF5702000u, 0x00094260u}, Command{0xF2000000u, 0x000FC07Cu}}) put(rdram, cursor, c);
    for (uint32_t list : wisps) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xBD000000u, 0});
    put(rdram, cursor, {0xB8000000u, 0});
    wr64::scenery_detail::overWater.store(wisps.empty() ? 0 : mist, std::memory_order_relaxed);
    arena.cursor = cursor;
}

void twilightCity(uint8_t* rdram, uint32_t bank) {
    constexpr uint32_t Course = 6, Front = 0x0D006800, Railing = 0x0E006800, Passage = 0x0E009800, TowerTexture = 0x0D009000;
    constexpr std::array<uint32_t, 3> Quays = {0x0E004800, 0x0E007800, 0x0E008800};
    const uint32_t bytes = word(rdram, SceneryBytes + Course * 4), table = word(rdram, SceneryRoots[0] + Course * 4), root = table & 0xFFFFFF, clear = word(rdram, SceneryRoots[5] + Course * 4);
    if (bytes < 8 || bytes > 0x40000u || (table >> 24) != 0x0D || (clear >> 24) != 0x0D) return;
    struct Part { uint32_t texture; std::array<Corner, 3> corners; };
    std::vector<Part> parts;
    std::vector<Point> taken;
    for (uint32_t roots : {SceneryRoots[0], SceneryRoots[1]})
        if (!walk(rdram, bank, bytes, word(rdram, roots + Course * 4) & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
            parts.push_back({texture, t});
            if (texture >= 0x0D000800 && texture <= 0x0D005800) for (const Corner& c : t) taken.push_back({c.x, c.y, c.z}); // Banners
        })) return;
    // The screens hang on the walls as well.
    walk(rdram, bank, bytes, word(rdram, SceneryRoots[4] + Course * 4) & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
        if (texture == TowerTexture) return;
        for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k) {
            const Corner &a = t[size_t(i)], &b = t[size_t((i + 1) % 3)];
            const float s = float(k) / 4.0f;
            taken.push_back({a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, a.z + (b.z - a.z) * s});
        }
    });
    const auto commands_of = [&](uint32_t at, std::vector<Command>& commands) {
        for (;; at += 8) {
            if (at + 8 > bytes || commands.size() > 64) return false;
            const Command c{word(rdram, bank + at), word(rdram, bank + at + 4)};
            if (c[0] == 0xB8000000u) return true;
            commands.push_back(c);
        }
    };
    std::vector<Command> commands;
    // The palms may have led the other list elsewhere already.
    const uint32_t bright_ = clear & 0xFFFFFF;
    const bool led = word(rdram, bank + bright_) == 0x00525464u;
    if (!commands_of(root, commands) || commands.size() < 4) return;
    std::vector<uint32_t> beams;
    if (led) for (uint32_t at = word(rdram, bank + bright_ + 20), i = 0; i < 64 && word(rdram, at) != 0xB8000000u; ++i, at += 8)
        if (word(rdram, at) == 0x06000000u && (word(rdram, at + 4) >> 24) == 0x0D) beams.push_back(word(rdram, at + 4) & 0xFFFFFF);

    std::vector<Wall> fronts, quays, passages, railings;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        Wall wall;
        const uint32_t texture = parts[i].texture;
        if (parts[i + 1].texture != texture || !wall_from(rdram, parts[i].corners, parts[i + 1].corners, wall)) continue;
        if (texture == Front) fronts.push_back(wall);
        else if (texture == Railing) railings.push_back(wall);
        else if (texture == Passage) passages.push_back(wall);
        else if (std::find(Quays.begin(), Quays.end(), texture) != Quays.end()) quays.push_back(wall);
        ++i;
    }
    // The game's own far towers get the same windows: four by four of the picture.
    for (uint32_t y = 0; y < 32; ++y) for (uint32_t x = 0; x < 32; x += 2) {
        const auto texel = [&](uint32_t column) { return uint32_t(CityTexels[(16 + y / 2) * 64 + 32 + column / 2]); };
        MEM_W(0, S32(bank + (TowerTexture & 0xFFFFFF) + (y * 32 + x) * 2)) = int32_t((texel(x) << 16) | texel(x + 1));
    }
    City city;
    for (const Wall& wall : fronts) {
        const bool tall = std::max(wall.corners[2].position[1], wall.corners[3].position[1]) > 1300.0f;
        dress(wall, tall ? Point{0.20f, 0.80f, 1.0f} : Point{1.0f, 0.28f, 0.72f}, city);
    }
    line(railings, city);
    hang(quays, taken, false, city);
    hang(passages, taken, true, city);
    drift(RT64::wr64WindFlag(0.9f, 0.10f), city);
    warn({0, 1840, 2400}, 420, city); warn({0, 1840, 3300}, 300, city);
    for (float x : {-625.0f, 625.0f}) warn({x, 1440, 2850}, 330, city);
    const Point middle = {2000, 0, -1500};
    for (const Shore& shore : {Shore{{-7600, 0, -4200}, {-7600, 0, 6200}, 13, 1800, 700, 2700}, Shore{{-6000, 0, 8900}, {7000, 0, 8900}, 16, 1900, 700, 3000},
        Shore{{10600, 0, -3600}, {9200, 0, 7000}, 13, 1800, 700, 2700}, Shore{{-3600, 0, -12000}, {9500, 0, -12000}, 16, 2000, 900, 3200}, Shore{{-5600, 0, -10600}, {-7200, 0, -5800}, 6, 1500, 700, 2300}})
        skyline(shore, middle, city);

    size_t needed = 4096 + CityTexels.size() * 2 + commands.size() * 8;
    for (const auto* groves : {&city.solid, &city.glow, &city.bright}) for (const Grove& grove : *groves) needed += modelBytes(grove.quads.size()) + 8;
    uint32_t cursor = room(rdram, needed);
    if (!cursor) return;
    // Without fog of its own the corners say how much of it a model takes.
    std::vector<uint32_t> solid, glow, bright;
    for (const Grove& grove : city.bright) bright.push_back(model(rdram, cursor, grove.quads, 26));
    for (const Grove& grove : city.solid) solid.push_back(model(rdram, cursor, grove.quads));
    for (const Grove& grove : city.glow) glow.push_back(model(rdram, cursor, grove.quads, 0));
    const uint32_t picture = writePicture(rdram, cursor, CityTexels), start = cursor;
    for (Command c : commands) put(rdram, cursor, c);
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB6000000u, 0x00020000u}); // The models bring their own light.
    usePicture(rdram, cursor, picture);
    for (uint32_t list : solid) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xB6000000u, 0x00010000u}); // No fog.
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xFC127FFEu, 0xFFFFF238u}); // The same picture; so written, it shines by itself.
    for (uint32_t list : bright) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xFCEFFFFFu, 0xFFFE793Cu}); // Only the color of the corners: a lamp to the shader.
    for (uint32_t list : glow) put(rdram, cursor, {0x06000000u, list});
    put(rdram, cursor, {0xE7000000u, 0});
    put(rdram, cursor, {0xB7000000u, 0x00030000u});
    put(rdram, cursor, {0xB8000000u, 0});
    lead(rdram, bank + root, start);
    arena.cursor = cursor;

    if (!beams.empty()) {
        softenColumns(rdram, soften(rdram, bank, bytes, beams));
        // The painted bulbs give way to the windows.
        for (uint32_t list : beams) {
            uint32_t texture = 0;
            clear_of(rdram, bank, list, texture, BulbTexture);
        }
        halos(rdram, bank + bright_, city);
    }
    std::vector<RT64::Wr64Lamp> lamps;
    for (const Lamp& lamp : city.lamps) lamps.push_back({lamp.at, lamp.color, {lamp.outward[0], lamp.outward[2]}});
    RT64::wr64Lamps.set(std::move(lamps));
}

// The pictures palms are made of, whole ones or trunk and crown.
struct PalmPicture { uint32_t course, texture; bool crown; };
constexpr std::array PalmPictures = {
    PalmPicture{0, 0x0D019DB0, false}, PalmPicture{0, 0x0D01ADB0, true}, PalmPicture{0, 0x0D01BDB0, true},
    PalmPicture{1, 0x0D005000, false}, PalmPicture{1, 0x0D007000, true}, PalmPicture{1, 0x0D008000, true}, PalmPicture{1, 0x0D006000, true},
    PalmPicture{2, 0x0D00A100, true}, PalmPicture{6, 0x0D00A800, true}, PalmPicture{7, 0x0D004000, true},
};
const PalmPicture* palmPicture(uint32_t course, uint32_t texture) {
    for (const PalmPicture& p : PalmPictures) if (p.course == course && p.texture == texture) return &p;
    return nullptr;
}
// Takes the painted palms out of a list that walk() has found sound.
void clearPalms(uint8_t* rdram, uint32_t bank, uint32_t course, uint32_t offset, uint32_t& texture) {
    for (;; offset += 8) {
        const uint32_t at = bank + offset, w0 = word(rdram, at), w1 = word(rdram, at + 4), opcode = w0 >> 24;
        if (opcode == 0xB8) return;
        if (opcode == 0xFD) texture = w1;
        if (opcode == 0x06) {
            clearPalms(rdram, bank, course, w1 & 0xFFFFFF, texture);
            if ((w0 >> 16) & 0xFF) return;
        }
        if ((opcode == 0xBF || opcode == 0xB5 || opcode == 0xB1) && palmPicture(course, texture)) {
            uint32_t here = at;
            put(rdram, here, {0, 0});
        }
    }
}

// Southern Island: where its walls stand on the beach.
bool rocks(uint8_t* rdram, uint32_t bank, uint32_t bytes, std::vector<Grove>& all) {
    constexpr uint32_t Course = 7;
    constexpr std::array<uint32_t, 3> Sand = {0x0E010A00, 0x0E011A00, 0x0E012A00};
    constexpr std::array<uint32_t, 3> Masonry = {0x0E017200, 0x0E018200, 0x0E00D000};
    std::vector<Ground> beach;
    std::vector<Edge> feet;
    for (uint32_t roots : {SceneryRoots[0], SceneryRoots[1]})
        if (!walk(rdram, bank, bytes, word(rdram, roots + Course * 4) & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
            if (std::find(Sand.begin(), Sand.end(), texture) != Sand.end()) beach.push_back({Point{t[0].x, t[0].y, t[0].z}, Point{t[1].x, t[1].y, t[1].z}, Point{t[2].x, t[2].y, t[2].z}});
            if (std::find(Masonry.begin(), Masonry.end(), texture) == Masonry.end()) return;
            const float low = std::min({t[0].y, t[1].y, t[2].y}), high = std::max({t[0].y, t[1].y, t[2].y});
            if (high < low + 60.0f) return;
            const float foot = low + 0.4f * (high - low); // Many rise a little along the way.
            for (int i = 0; i < 3; ++i) {
                const Corner &a = t[size_t(i)], &b = t[size_t((i + 1) % 3)];
                if (a.y < foot && b.y < foot) feet.push_back({{a.x, a.y, a.z}, {b.x, b.y, b.z}});
            }
        })) return false;
    all = strew(feet, beach);
    return true;
}

// Sunset Bay's banks of earth, two triangles each.
std::vector<Grove> banks(uint8_t* rdram, const std::vector<std::array<Corner, 3>>& triangles) {
    std::vector<Grove> all;
    for (size_t i = 0; i + 1 < triangles.size(); ++i) {
        const auto &a = triangles[i], &b = triangles[i + 1];
        Wall wall;
        if (!wall_from(rdram, a, b, wall)) continue;
        Grove grove;
        hem(wall, {1.95f, 1.80f, 0.85f}, grove.quads);
        if (!grove.quads.empty()) all.push_back(std::move(grove));
        ++i;
    }
    return all;
}

// Real palms in the place of the painted ones.
void palms(uint8_t* rdram, uint32_t course, uint32_t bank) {
    const uint32_t bytes = word(rdram, SceneryBytes + course * 4);
    if (bytes < 8 || bytes > 0x40000u) return;
    std::vector<Ground> triangles, ground;
    std::vector<uint32_t> roots;
    std::vector<std::array<Corner, 3>> earth;
    uint32_t home = 0; // The list with the crowns; the last such call in it.
    size_t after = 0;
    for (uint32_t table : SceneryRoots) {
        const uint32_t root = word(rdram, table + course * 4);
        if ((root >> 24) != 0x0D || std::find(roots.begin(), roots.end(), root & 0xFFFFFF) != roots.end()) continue;
        const uint32_t start = root & 0xFFFFFF;
        bool any = false;
        // One that leads elsewhere already has no palms left to find.
        if (start + 8 <= bytes && word(rdram, bank + start) == 0x00525464u) continue;
        if (!walk(rdram, bank, bytes, start, [&](uint32_t texture, const std::array<Corner, 3>& t) {
            const PalmPicture* picture = palmPicture(course, texture);
            if (course == 2 && texture == BankTexture) earth.push_back(t);
            if (!picture) { ground.push_back({Point{t[0].x, t[0].y, t[0].z}, Point{t[1].x, t[1].y, t[1].z}, Point{t[2].x, t[2].y, t[2].z}}); return; }
            any = true;
            if (picture->crown) home = start;
            triangles.push_back({Point{t[0].x, t[0].y, t[0].z}, Point{t[1].x, t[1].y, t[1].z}, Point{t[2].x, t[2].y, t[2].z}});
        })) return;
        if (any) roots.push_back(start);
    }
    if (!home) return;
    std::vector<Command> commands;
    for (uint32_t at = home;; at += 8) {
        if (at + 8 > bytes || commands.size() > 64) return;
        const Command c{word(rdram, bank + at), word(rdram, bank + at + 4)};
        if (c[0] == 0xB8000000u) break;
        commands.push_back(c);
        bool crowns = false;
        if (c[0] == 0x06000000u) walk(rdram, bank, bytes, c[1] & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>&) {
            const PalmPicture* picture = palmPicture(course, texture);
            crowns |= picture && picture->crown;
        });
        if (crowns) after = commands.size();
    }
    if (commands.size() < 4 || after == 0) return; // No room for the way out.

    const std::vector<Palm> found = palms_of(triangles);
    std::vector<std::vector<Quad>> models;
    size_t needed = 4096 + PalmTexels.size() * 2 + commands.size() * 8;
    for (const Palm& palm : found) {
        models.emplace_back();
        grow(palm, models.back());
        needed += modelBytes(models.back().size()) + 8;
    }
    if (models.empty()) return;
    std::vector<Grove> bushes = wild(rdram, course, bank);
    for (Grove& grove : banks(rdram, earth)) bushes.push_back(std::move(grove));
    for (const Palm& palm : found) {
        Grove grove;
        surround(palm.foot, ground, course < 2 ? Point{1.0f, 1.45f, 0.75f} : Point{0.95f, 1.15f, 0.80f}, grove.quads);
        if (!grove.quads.empty()) bushes.push_back(std::move(grove));
    }
    if (!bushes.empty()) needed += TreeTexels.size() * 2 + 128;
    std::vector<Grove> stones;
    if (course == 7 && !rocks(rdram, bank, bytes, stones)) return;
    if (!stones.empty()) needed += HarborTexels.size() * 2 + 128;
    for (const Grove& grove : stones) needed += modelBytes(grove.quads.size()) + 8;
    for (const Grove& grove : bushes) needed += modelBytes(grove.quads.size()) + 8;
    uint32_t cursor = room(rdram, needed);
    if (!cursor) return;
    std::vector<uint32_t> lists;
    for (const auto& quads : models) lists.push_back(model(rdram, cursor, quads));
    std::vector<uint32_t> green;
    for (const Grove& grove : bushes) green.push_back(model(rdram, cursor, grove.quads));
    std::vector<uint32_t> boulders;
    for (const Grove& grove : stones) boulders.push_back(model(rdram, cursor, grove.quads));
    const uint32_t stone = stones.empty() ? 0 : writePicture(rdram, cursor, HarborTexels);
    const uint32_t leaves = bushes.empty() ? 0 : writePicture(rdram, cursor);
    const uint32_t picture = writePicture(rdram, cursor, PalmTexels), root = cursor;
    // These courses light their palms; the models bring their own light.
    const bool lit = course == 2 || course == 7;
    for (size_t i = 0; i < commands.size(); ++i) {
        put(rdram, cursor, commands[i]);
        if (i + 1 != after) continue;
        if (lit) put(rdram, cursor, {0xB6000000u, 0x00020000u});
        usePicture(rdram, cursor, picture);
        for (uint32_t list : lists) put(rdram, cursor, {0x06000000u, list});
        if (leaves) usePicture(rdram, cursor, leaves);
        for (uint32_t list : green) put(rdram, cursor, {0x06000000u, list});
        if (stone) usePicture(rdram, cursor, stone);
        for (uint32_t list : boulders) put(rdram, cursor, {0x06000000u, list});
        if (lit) put(rdram, cursor, {0xB7000000u, 0x00020000u});
    }
    put(rdram, cursor, {0xB8000000u, 0});
    arena.cursor = cursor;
    for (uint32_t start : roots) {
        uint32_t texture = 0;
        clearPalms(rdram, bank, course, start, texture);
    }
    lead(rdram, bank + home, root);
}

// Painted plants and what the wind does to them: how far their tips bend and
// how much they flutter. The foot of the picture stays where it is.
enum class Grows { Up, Down, Trunk, Crown };
struct Plant { uint32_t course, texture; Grows grows; float bend, flutter; };
constexpr std::array Plants = {
    Plant{0, 0x0D019DB0, Grows::Trunk, 1.00f, 0.00f}, Plant{0, 0x0D01ADB0, Grows::Crown, 1.00f, 0.60f},
    Plant{0, 0x0D01BDB0, Grows::Crown, 1.00f, 0.60f}, Plant{0, 0x0D00CDB0, Grows::Down, 0.04f, 0.16f}, // Palms, thatch
    Plant{1, 0x0D005000, Grows::Trunk, 1.00f, 0.00f}, Plant{1, 0x0D007000, Grows::Crown, 1.00f, 0.60f},
    Plant{1, 0x0D008000, Grows::Crown, 1.00f, 0.60f}, Plant{1, 0x0D006000, Grows::Up, 0.90f, 0.45f}, // Palms
    Plant{2, 0x0D00A100, Grows::Up, 0.80f, 0.45f}, Plant{2, 0x0D009900, Grows::Down, 0.00f, 0.14f}, // Palms, thatch
    Plant{3, 0x0D00CA00, Grows::Up, 0.30f, 0.30f}, // Bare trees
    Plant{4, 0x0E005000, Grows::Up, 0.38f, 0.25f}, Plant{4, 0x0D000000, Grows::Up, 0.16f, 0.35f}, // Reeds, hedges
    Plant{4, 0x0E007000, Grows::Up, 0.16f, 0.10f}, Plant{4, 0x0E008000, Grows::Up, 0.24f, 0.15f}, // Painted woods
    Plant{6, 0x0D00A800, Grows::Up, 0.80f, 0.45f}, Plant{7, 0x0D004000, Grows::Up, 0.80f, 0.45f}, // Palms
};
constexpr float PalmHeight = 480.0f; // Where a palm of several parts bends in full.

// Notes the motion in the flag word of each vertex, which the game never reads.
void letSway(uint8_t* rdram, uint32_t course, uint32_t bank) {
    const uint32_t bytes = word(rdram, SceneryBytes + course * 4);
    if (bytes < 8 || bytes > 0x40000u) return;
    struct Part { const Plant* plant; std::array<Corner, 3> corners; };
    std::vector<Part> parts;
    std::vector<Corner> feet;
    std::array<uint32_t, SceneryRoots.size()> done{};
    for (size_t i = 0; i < SceneryRoots.size(); ++i) {
        const uint32_t root = word(rdram, SceneryRoots[i] + course * 4);
        if ((root >> 24) != 0x0D || std::find(done.begin(), done.end(), root) != done.end()) continue;
        done[i] = root;
        if (!walk(rdram, bank, bytes, root & 0xFFFFFF, [&](uint32_t texture, const std::array<Corner, 3>& t) {
            for (const Plant& plant : Plants) if (plant.course == course && plant.texture == texture) {
                parts.push_back({&plant, t});
                if (plant.grows == Grows::Trunk) for (const Corner& c : t) if (c.t > 512.0f) feet.push_back(c);
            }
        })) return; // Not the bank this course should have.
    }
    for (const auto& [plant, t] : parts) {
        const auto [low, high] = std::minmax({t[0].t, t[1].t, t[2].t});
        for (const Corner& c : t) {
            float share = high > low ? (c.t - low) / (high - low) : 0.0f; // From the top of the picture down.
            if (plant->grows == Grows::Up) share = 1.0f - share;
            else if (plant->grows != Grows::Down) {
                // The parts of a palm bend as one, by their height above its foot.
                float nearest = 300.0f * 300.0f, foot = c.y;
                for (const Corner& f : feet) {
                    const float dx = f.x - c.x, dz = f.z - c.z, away = dx * dx + dz * dz;
                    if (f.y <= c.y && away < nearest) { nearest = away; foot = f.y; }
                }
                share = std::pow(std::clamp((c.y - foot) / PalmHeight, 0.0f, 1.0f), 1.4f);
            }
            const uint16_t motion = RT64::wr64WindFlag(plant->bend * share, plant->grows == Grows::Crown ? plant->flutter : plant->flutter * share);
            MEM_H(6, S32(c.vertex)) = int16_t(motion);
        }
    }
}
}

namespace wr64::scenery_detail {
static_assert([] {
    for (uint32_t course = 0; course < 9; ++course)
        if (sways(course) != std::any_of(Plants.begin(), Plants.end(), [&](const Plant& plant) { return plant.course == course; })) return false;
    return true;
}(), "sways() names the courses that have plants");
void set_enabled(uint32_t course, bool enabled) {
    if (course < selected.size()) selected[course].store(enabled, std::memory_order_relaxed);
}
void course_loaded(uint8_t* rdram) {
    if (!rdram) return;
    const uint32_t course = word(rdram, CourseNumber), bank = word(rdram, SceneryBank);
    if (bank < 0x80000000u || (bank & 7) || bank > 0x80800000u - 0x40000u) return;
    RT64::wr64Lamps.set({});
    overWater.store(0, std::memory_order_relaxed);
    restoreColumns(rdram);
    if (sways(course)) letSway(rdram, course, bank);
    if (!available(course) || !selected[course].load(std::memory_order_relaxed)) return;
    arena.cursor = 0;
    palms(rdram, course, bank);
    if (course == 2) sunsetBay(rdram, bank);
    if (course == 4) drakeLake(rdram, bank);
    if (course == 5) portBlue(rdram, bank);
    if (course == 6) twilightCity(rdram, bank);
}
void forget() { arena = {}; columns.clear(); RT64::wr64Lamps.set({}); overWater.store(0, std::memory_order_relaxed); }
}
