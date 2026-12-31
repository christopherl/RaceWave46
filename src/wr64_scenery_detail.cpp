#include "wr64_scenery_detail.hpp"
#include "wr64_scenery_geometry.hpp"
#include "wr64_palm_texture.hpp"
#include "wr64_tree_texture.hpp"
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

void writeVertex(uint8_t* rdram, uint32_t& address, const Vertex& v) {
    const auto pair = [](int a, int b) { return (uint32_t(uint16_t(a)) << 16) | uint16_t(b); };
    put(rdram, address, {pair(v.position[0], v.position[1]), pair(v.position[2], int16_t(v.motion))});
    put(rdram, address, {pair(v.texcoord[0], v.texcoord[1]),
        (uint32_t(v.color[0]) << 24) | (uint32_t(v.color[1]) << 16) | (uint32_t(v.color[2]) << 8) | 0xFF});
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
uint32_t model(uint8_t* rdram, uint32_t& cursor, const std::vector<Quad>& quads) {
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
    for (const Quad& quad : quads) for (const Vertex& v : quad) writeVertex(rdram, cursor, v);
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

// Sunset Bay's banks of earth, two triangles each.
std::vector<Grove> banks(uint8_t* rdram, const std::vector<std::array<Corner, 3>>& triangles) {
    std::vector<Grove> all;
    for (size_t i = 0; i + 1 < triangles.size(); ++i) {
        const auto &a = triangles[i], &b = triangles[i + 1];
        if (a[0].vertex != b[0].vertex || a[2].vertex != b[1].vertex) continue;
        std::array<WallCorner, 4> corners;
        Point outward{};
        const std::array<Corner, 4> around = {a[0], a[1], a[2], b[2]};
        for (uint32_t k = 0; k < 4; ++k) {
            const uint32_t texel = word(rdram, around[k].vertex + 8), normal = word(rdram, around[k].vertex + 12);
            corners[k] = {{around[k].x, around[k].y, around[k].z}, {float(int16_t(texel >> 16)) / 32.0f, float(int16_t(texel)) / 32.0f}};
            for (uint32_t axis = 0; axis < 3; ++axis) outward[axis] += float(int8_t(normal >> (24 - axis * 8)));
        }
        Wall wall;
        if (!wall_of(corners, outward, wall)) continue;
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
    for (const Grove& grove : bushes) needed += modelBytes(grove.quads.size()) + 8;
    uint32_t cursor = room(rdram, needed);
    if (!cursor) return;
    std::vector<uint32_t> lists;
    for (const auto& quads : models) lists.push_back(model(rdram, cursor, quads));
    std::vector<uint32_t> green;
    for (const Grove& grove : bushes) green.push_back(model(rdram, cursor, grove.quads));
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
    if (sways(course)) letSway(rdram, course, bank);
    if (!available(course) || !selected[course].load(std::memory_order_relaxed)) return;
    arena.cursor = 0;
    palms(rdram, course, bank);
    if (course == 2) sunsetBay(rdram, bank);
    if (course == 4) drakeLake(rdram, bank);
}
void forget() { arena = {}; }
}
