#include "wr64_rider_detail.hpp"
#include "wr64_rider_geometry.hpp"
#include "librecomp/addresses.hpp"
#include "recomp.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

// The smoothed models are computed from the user's own ROM data each time the
// game runs. Nothing derived from the game's assets is stored or distributed.
namespace {
using namespace wr64::rider_geometry;
constexpr uint32_t PartTable = 0x800DACD0, PartTableStride = 0x44;
constexpr uint32_t SlotTable = 0x801CE740, LoadMode = 0x801CE73C;
constexpr uint32_t MaxSlots = 8, MaxFiles = 8, MaxFileBytes = 0x14000;
constexpr uint32_t NativeEnd = 0x80800000, MaxCommands = 512, CacheSize = 51;
constexpr uint32_t VerticesPerLoad = 45, VertexBytes = 16;
// Every rider file at every native load slot fits, so nothing is ever evicted
// while the renderer could still be reading it.
constexpr size_t ArenaBytes = 14u * 1024u * 1024u;

using Command = std::array<uint32_t, 2>;
// The native list start is replaced by a jump to the smoothed list. Textures,
// palettes and matrices stay native, and so does everything the game itself
// does with the list address.
constexpr uint32_t JumpCommands = 5;

std::atomic_bool selected{false};

struct Entry { std::vector<Command> source; std::vector<Triangle> triangles; uint32_t address = 0; };
struct Arena {
    uint8_t* rdram = nullptr;
    uint32_t cursor = 0, end = 0;
    bool failed = false;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, Entry> entries;
} arena;

uint32_t word(uint8_t* rdram, uint32_t address) { return MEM_W(0, S32(address)); }
void put(uint8_t* rdram, uint32_t address, uint32_t value) { MEM_W(0, S32(address)) = value; }
void put(uint8_t* rdram, uint32_t& address, Command command) {
    put(rdram, address, command[0]);
    put(rdram, address + 4, command[1]);
    address += 8;
}

Vertex readVertex(uint8_t* rdram, uint32_t address) {
    const uint32_t a = word(rdram, address), b = word(rdram, address + 4);
    const uint32_t c = word(rdram, address + 8), d = word(rdram, address + 12);
    return {{int16_t(a >> 16), int16_t(a), int16_t(b >> 16)}, uint16_t(b),
        {int16_t(c >> 16), int16_t(c)}, {int8_t(d >> 24), int8_t(d >> 16), int8_t(d >> 8)}, uint8_t(d)};
}
void writeVertex(uint8_t* rdram, uint32_t address, const Vertex& v) {
    const auto pair = [](int a, int b) { return (uint32_t(uint16_t(a)) << 16) | uint16_t(b); };
    put(rdram, address, pair(v.position[0], v.position[1]));
    put(rdram, address + 4, pair(v.position[2], v.flag));
    put(rdram, address + 8, pair(v.texcoord[0], v.texcoord[1]));
    put(rdram, address + 12, (uint32_t(uint8_t(v.normal[0])) << 24) | (uint32_t(uint8_t(v.normal[1])) << 16) |
        (uint32_t(uint8_t(v.normal[2])) << 8) | v.alpha);
}

// A list split into state commands and the triangles drawn after each of them.
struct Step { Command command{}; size_t first = 0, count = 0; bool triangles = false; };
struct Part { std::vector<Command> source; std::vector<Step> steps; std::vector<Triangle> triangles; };

bool stateCommand(uint32_t opcode) {
    switch (opcode) {
    case 0xB6: case 0xB7: case 0xB9: case 0xBA: case 0xBB: case 0xBC:
    case 0xE6: case 0xE7: case 0xE8: case 0xF0: case 0xF2: case 0xF3: case 0xF5:
    case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: return true;
    default: return false;
    }
}
// Anything unexpected rejects the part, which then keeps its native model.
bool readPart(uint8_t* rdram, uint32_t file, uint32_t relocation, uint32_t offset, Part& part) {
    if ((offset & 7) || offset >= MaxFileBytes) return false;
    std::array<Vertex, CacheSize> cache{};
    std::array<bool, CacheSize> loaded{};
    for (uint32_t i = 0; i < MaxCommands; ++i) {
        const uint32_t address = file + offset + i * 8;
        if (offset + i * 8 + 8 > MaxFileBytes) return false;
        const Command c{word(rdram, address), word(rdram, address + 4)};
        const uint32_t opcode = c[0] >> 24;
        part.source.push_back(c);
        if (opcode == 0xB8) return part.source.size() >= JumpCommands && !part.triangles.empty();
        if (opcode == 0x04) {
            const uint32_t count = (c[0] >> 9) & 0x7F, first = ((c[0] >> 16) & 0xFF) / 5;
            const uint32_t source = (c[1] & 0x00FFFFFF) - relocation;
            if ((c[1] >> 24) != 8 || (source & 7) || !count || first + count > CacheSize ||
                source >= MaxFileBytes || count * VertexBytes > MaxFileBytes - source) return false;
            for (uint32_t v = 0; v < count; ++v) {
                cache[first + v] = readVertex(rdram, file + source + v * VertexBytes);
                loaded[first + v] = true;
            }
            continue;
        }
        const auto triangle = [&](uint32_t a, uint32_t b, uint32_t d) {
            if (a >= CacheSize || b >= CacheSize || d >= CacheSize || !loaded[a] || !loaded[b] || !loaded[d]) return false;
            if (part.steps.empty() || !part.steps.back().triangles)
                part.steps.push_back({{}, part.triangles.size(), 0, true});
            ++part.steps.back().count;
            part.triangles.push_back({cache[a], cache[b], cache[d]});
            return true;
        };
        const auto index = [](uint32_t value, uint32_t shift) { return ((value >> shift) & 0xFF) / 5; };
        if (opcode == 0xBF) {
            if (!triangle(index(c[1], 16), index(c[1], 8), index(c[1], 0))) return false;
        } else if (opcode == 0xB1) {
            if (!triangle(index(c[0], 16), index(c[0], 8), index(c[0], 0)) ||
                !triangle(index(c[1], 16), index(c[1], 8), index(c[1], 0))) return false;
        } else if (opcode == 0xB5) {
            const uint32_t a = index(c[1], 24);
            if (!triangle(a, index(c[1], 16), index(c[1], 8)) ||
                !triangle(a, index(c[1], 8), index(c[1], 0))) return false;
        } else if (stateCommand(opcode)) part.steps.push_back({c});
        else return false;
    }
    return false;
}

// Vertices, then the display list that follows them. Returns the list address.
uint32_t writePart(uint8_t* rdram, const Part& part, uint32_t partIndex) {
    const auto refined = refine(part.triangles, partIndex);
    if (refined.size() != part.triangles.size()) return 0;
    struct Load { uint32_t address; std::vector<std::array<uint8_t, 3>> triangles; uint32_t vertices; };
    std::vector<Vertex> vertices;
    std::vector<std::vector<Load>> loads(part.steps.size());
    size_t commands = 1;
    for (size_t s = 0; s < part.steps.size(); ++s) {
        const Step& step = part.steps[s];
        if (!step.triangles) { ++commands; continue; }
        for (size_t t = step.first; t < step.first + step.count; ++t) {
            // Share the vertices inside one patch: 15 for 16 triangles. Larger
            // patches continue in further loads.
            std::vector<Vertex> unique;
            std::vector<std::array<uint8_t, 3>> indices;
            const auto flush = [&]() {
                if (!indices.empty()) {
                    if (loads[s].empty() || loads[s].back().vertices + unique.size() > VerticesPerLoad)
                        loads[s].push_back({uint32_t(vertices.size() * VertexBytes), {}, 0});
                    Load& load = loads[s].back();
                    for (auto index : indices) {
                        for (auto& i : index) i = uint8_t(i + load.vertices);
                        load.triangles.push_back(index);
                    }
                    load.vertices += uint32_t(unique.size());
                    vertices.insert(vertices.end(), unique.begin(), unique.end());
                }
                unique.clear();
                indices.clear();
            };
            for (const Triangle& triangle : refined[t]) {
                if (unique.size() + 3 > VerticesPerLoad) flush();
                std::array<uint8_t, 3> index{};
                for (int i = 0; i < 3; ++i) {
                    size_t found = 0;
                    while (found < unique.size() && !(unique[found] == triangle[i])) ++found;
                    if (found == unique.size()) unique.push_back(triangle[i]);
                    index[i] = uint8_t(found);
                }
                // Integer rounding may collapse a sliver on the smallest details.
                if (index[0] != index[1] && index[1] != index[2] && index[2] != index[0]) indices.push_back(index);
            }
            flush();
        }
        for (const Load& load : loads[s]) commands += 1 + load.triangles.size();
    }
    const size_t bytes = vertices.size() * VertexBytes + commands * 8;
    if (vertices.empty() || bytes > arena.end - arena.cursor) return 0;
    const uint32_t base = arena.cursor;
    for (size_t i = 0; i < vertices.size(); ++i) writeVertex(rdram, base + uint32_t(i * VertexBytes), vertices[i]);
    const uint32_t list = base + uint32_t(vertices.size() * VertexBytes);
    uint32_t cursor = list;
    for (size_t s = 0; s < part.steps.size(); ++s) {
        if (!part.steps[s].triangles) { put(rdram, cursor, part.steps[s].command); continue; }
        for (const Load& load : loads[s]) {
            put(rdram, cursor, Command{0x04000000u | (load.vertices << 9) | (load.vertices * VertexBytes - 1), base + load.address});
            for (const auto& t : load.triangles)
                put(rdram, cursor, Command{0xBF000000u, (uint32_t(t[0] * 5) << 16) | (uint32_t(t[1] * 5) << 8) | uint32_t(t[2] * 5)});
        }
    }
    put(rdram, cursor, Command{0xB8000000u, 0});
    arena.cursor = (cursor + 15) & ~15u;
    return list;
}

bool ready(uint8_t* rdram) {
    if (arena.rdram == rdram) return !arena.failed;
    arena = {};
    arena.rdram = rdram;
    auto* memory = static_cast<uint8_t*>(recomp::alloc(rdram, ArenaBytes));
    arena.failed = !memory;
    if (arena.failed) return false;
    arena.cursor = 0x80000000u + ((uint32_t(memory - rdram) + 15) & ~15u);
    arena.end = 0x80000000u + uint32_t(memory - rdram + ArenaBytes);
    return true;
}
}

namespace wr64::rider_detail {
void set_enabled(bool value) { selected.store(value, std::memory_order_relaxed); }
bool enabled() { return selected.load(std::memory_order_relaxed); }
}

extern "C" void wr64_rider_detail_loaded(uint8_t* rdram, uint32_t file, uint32_t slot) {
    // Original neither reads nor changes the native model.
    if (!wr64::rider_detail::enabled() || !rdram || slot >= MaxSlots) return;
    if (file < 0x80000000u || (file & 7) || file > NativeEnd - MaxFileBytes) return;
    const uint32_t record = word(rdram, SlotTable + slot * 4);
    const uint32_t index = record >> 16, distant = record & 0xFFFF;
    if (index >= MaxFiles || distant > 1) return;
    // func_80095CE8 picks the same segment-8 offset for this slot.
    const uint32_t mode = word(rdram, LoadMode);
    const uint32_t offsets = mode == 2 || mode == 3 ? 0x800DABA0 : mode == 4 ? 0x800DABC0 : 0x800DAB90;
    const uint32_t relocation = word(rdram, offsets + slot * 4) & 0x00FFFFFF;
    if (!ready(rdram)) return;
    // A near file holds one model; a distant file holds two levels of detail.
    for (uint32_t level = distant; level <= distant * 2; ++level) for (uint32_t p = 0; p < PartCount; ++p) {
        const uint32_t pointer = word(rdram, PartTable + (index * 3 + level) * PartTableStride + p * 4);
        const uint32_t offset = pointer & 0x00FFFFFF;
        Part part;
        if ((pointer >> 24) != 8 || !readPart(rdram, file, relocation, offset, part)) continue;
        auto& entry = arena.entries[{file, relocation, (index * 3 + level) * PartCount + p}];
        if (!entry.address || entry.source != part.source || entry.triangles != part.triangles) {
            entry.address = writePart(rdram, part, p);
            entry.source = part.source;
            entry.triangles = part.triangles;
        }
        if (!entry.address) continue;
        uint32_t cursor = file + offset;
        put(rdram, cursor, Command{0x00525464u, 0x10000064u}); // gEXEnable
        put(rdram, cursor, Command{0x6400002Cu, 1});           // gEXSetRDRAMExtended(true)
        put(rdram, cursor, Command{0x06000000u, entry.address});
        put(rdram, cursor, Command{0x6400002Cu, 0});
        put(rdram, cursor, Command{0xB8000000u, 0});
    }
}

extern "C" void wr64_rider_detail_forget(void) { arena = {}; }
