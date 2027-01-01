#include "wr64_crater.hpp"
#include "wr64_crater_menu.hpp"
#include "wr64_crater_name.hpp"

#include "recomp.h"
#include "librecomp/addresses.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

extern "C" {
void func_80094338(uint8_t*, recomp_context*); // A panel.
void func_801E946C(uint8_t*, recomp_context*); // The color of words.
void func_801E3EE0(uint8_t*, recomp_context*); // A picture of words.
}

namespace {
using namespace wr64::crater;
struct { uint8_t* rdram = nullptr; uint32_t name = 0, title = 0, land = 0, lap = 0; } own;

void put(uint8_t* rdram, uint32_t& at, uint32_t high, uint32_t low) {
    MEM_W(0, S32(at)) = int32_t(high);
    MEM_W(4, S32(at)) = int32_t(low);
    at += 8;
}
// Our memory lies beyond what the game knows; the renderer looks there only when told to.
constexpr std::array<uint32_t, 2> Extensions{0x00525464, 0x10000064}, Beyond{0x6400002C, 1}, Within{0x6400002C, 0};
struct Corner { std::array<float, 3> at; std::array<int, 3> color; };
using Patch = std::array<Corner, 4>;

// The game shows a model of each course from the same place; ours is the course
// itself, made as small as the others by a matrix.
constexpr uint32_t QuadsPerLoad = 11, VertexBytes = 16;
size_t bytesFor(size_t quads) { return quads * (4 * VertexBytes + 8) + (quads / QuadsPerLoad + 1) * 8 + 128; }

uint32_t list(uint8_t* rdram, uint32_t& cursor, uint32_t matrix, const std::vector<Patch>& patches, bool deep) {
    const uint32_t vertices = cursor;
    for (const Patch& patch : patches) for (const Corner& corner : patch) {
        const auto half = [](float value) { return uint32_t(uint16_t(int16_t(std::lround(std::clamp(value, -32000.0f, 32000.0f))))); };
        put(rdram, cursor, half(corner.at[0]) << 16 | half(corner.at[1]), half(corner.at[2]) << 16);
        put(rdram, cursor, 0, uint32_t(corner.color[0]) << 24 | uint32_t(corner.color[1]) << 16 | uint32_t(corner.color[2]) << 8 | 0xFF);
    }
    const uint32_t start = cursor;
    put(rdram, cursor, 0xE7000000, 0);
    put(rdram, cursor, 0xBC000002, 0x80000040);
    put(rdram, cursor, 0xBB000000, 0x00800080);
    put(rdram, cursor, 0xFC327E64, 0xFFFFFBFD); // The color of a corner times the one below.
    put(rdram, cursor, 0xFA000000, 0xFFFFFFFF);
    put(rdram, cursor, 0xB6000000, deep ? 0x00022000 : 0x00022001); // No lamps, both sides.
    put(rdram, cursor, 0x01040040, matrix);
    for (size_t first = 0; first < patches.size(); first += QuadsPerLoad) {
        const uint32_t count = uint32_t(std::min<size_t>(QuadsPerLoad, patches.size() - first));
        put(rdram, cursor, 0x04000000u | (count * 4 << 9) | (count * 4 * VertexBytes - 1), vertices + uint32_t(first) * 4 * VertexBytes);
        for (uint32_t q = 0; q < count; ++q) {
            const uint32_t v = q * 20;
            put(rdram, cursor, 0xB5000000u, v << 24 | (v + 5) << 16 | (v + 10) << 8 | (v + 15));
        }
    }
    put(rdram, cursor, 0xBD000000, 0);
    put(rdram, cursor, 0xE7000000, 0);
    put(rdram, cursor, 0xB7000000, deep ? 0x00022000 : 0x00022001);
    put(rdram, cursor, 0xB8000000, 0);
    return start;
}

void band(std::vector<Patch>& out, const std::vector<Point>& way, bool closed, float wide, float high, std::array<int, 3> color) {
    const size_t count = way.size();
    const auto side = [&](size_t i, float sign) {
        const Point& before = way[closed ? (i + count - 1) % count : i ? i - 1 : 0];
        const Point& after = way[closed ? (i + 1) % count : std::min(i + 1, count - 1)];
        const float dx = after[0] - before[0], dz = after[2] - before[2], length = std::max(std::hypot(dx, dz), 1.0f);
        return Corner{{way[i][0] - dz / length * wide * 0.5f * sign, high, way[i][2] + dx / length * wide * 0.5f * sign}, color};
    };
    for (size_t i = 0; i + (closed ? 0 : 1) < count; ++i) {
        const size_t next = (i + 1) % count;
        out.push_back({side(i, -1), side(next, -1), side(next, 1), side(i, 1)});
    }
}

bool ready(uint8_t* rdram) {
    if (own.rdram == rdram) return own.name != 0;
    own = {rdram};
    const Course course = build();
    std::vector<Patch> land, lap;
    constexpr float Wide = 32000.0f, Deep = -30.0f;
    const std::array<int, 3> water{17, 30, 36};
    land.push_back({Corner{{-Wide, Deep, -Wide}, water}, Corner{{Wide, Deep, -Wide}, water}, Corner{{Wide, Deep, Wide}, water}, Corner{{-Wide, Deep, Wide}, water}});
    const auto add = [&](const std::vector<Grove>& groves, bool glows) {
        for (const auto& grove : groves) for (const auto& quad : grove.quads) {
            Patch patch;
            for (size_t k = 0; k < 4; ++k) {
                for (size_t axis = 0; axis < 3; ++axis) {
                    patch[k].at[axis] = float(quad[k].position[axis]);
                    patch[k].color[axis] = glows ? std::array{255, 96, 14}[axis]
                        : std::clamp(int(float(quad[k].color[axis]) * std::array{0.86f, 0.56f, 0.47f}[axis]), 0, 255);
                }
            }
            land.push_back(patch);
        }
    };
    add(course.rock, false);
    add(course.lava, true);
    float reach = 1;
    for (const Point& p : course.middle) reach = std::max({reach, std::abs(p[0]), std::abs(p[2])});
    const float scale = 520.0f / reach;
    for (const auto& channel : course.channels) band(lap, channel.way, false, 14.0f / scale, 0, {255, 170, 30});
    band(lap, course.middle, true, 30.0f / scale, 0, {255, 14, 9});
    // Where it starts and which way.
    const Point &from = course.middle[0], &to = course.middle[1];
    const float length = std::max(std::hypot(to[0] - from[0], to[2] - from[2]), 1.0f), dx = (to[0] - from[0]) / length, dz = (to[2] - from[2]) / length;
    const auto spot = [&](float along, float aside) { return Corner{{from[0] + (dx * along - dz * aside) / scale, 9.0f / scale, from[2] + (dz * along + dx * aside) / scale}, {255, 255, 255}}; };
    lap.push_back({spot(-18, -50), spot(-6, -50), spot(-6, 50), spot(-18, 50)});
    lap.push_back({spot(0, -20), spot(34, -20), spot(34, 20), spot(0, 20)});
    lap.push_back({spot(34, -50), spot(78, 0), spot(78, 0), spot(34, 50)});

    const size_t bytes = 16 + CraterName.size() + CraterTitle.size() + 64 + 8 + bytesFor(land.size()) + bytesFor(lap.size());
    auto* memory = static_cast<uint8_t*>(recomp::alloc(rdram, bytes));
    if (!memory) return false;
    uint32_t cursor = 0x80000000u + ((uint32_t(memory - rdram) + 15) & ~15u);
    own.name = cursor;
    for (uint8_t value : CraterName) { MEM_B(0, S32(cursor)) = int8_t(value); ++cursor; }
    own.title = cursor;
    for (uint8_t value : CraterTitle) { MEM_B(0, S32(cursor)) = int8_t(value); ++cursor; }
    cursor = (cursor + 15) & ~15u;
    const uint32_t matrix = cursor;
    std::array<int32_t, 16> cells{};
    cells[0] = cells[5] = cells[10] = int32_t(std::lround(scale * 65536.0f));
    cells[15] = 65536;
    for (int part = 0; part < 2; ++part) for (int i = 0; i < 16; i += 2) {
        const auto piece = [&](int32_t value) { return uint32_t(part == 0 ? uint32_t(value) >> 16 : uint32_t(value) & 0xFFFF); };
        MEM_W(0, S32(cursor)) = int32_t(piece(cells[i]) << 16 | piece(cells[i + 1]));
        cursor += 4;
    }
    own.land = list(rdram, cursor, matrix, land, true);
    own.lap = list(rdram, cursor, matrix, lap, false);
    return true;
}
}

// The game writes with pictures of words, in tables by size: where each one is
// and how wide. Ours take places it does not use.
struct Words { uint32_t size, table, host, ours; };
constexpr Words Small{1, 0x80226568, 12, 66}, Large{2, 0x80226A48, 12, 23};

// Before it writes anything: in a race on the crater the host's name is the crater's.
extern "C" void wr64_crater_name(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t size = uint32_t(ctx->r5), id = uint32_t(ctx->r6);
    const Words& words = size == Large.size ? Large : Small;
    if (size != words.size || (id != words.ours && (id != words.host || !racing(rdram))) || !ready(rdram)) return;
    const int32_t wide = int32_t(size == Large.size ? CraterTitleWidth : CraterNameWidth);
    if (id == words.host) {
        ctx->r6 = words.ours;
        ctx->r7 = S32(int32_t(ctx->r7) - (wide - MEM_W(4, S32(words.table + words.host * 8))) / 2);
    }
    MEM_W(0, S32(words.table + words.ours * 8)) = int32_t(size == Large.size ? own.title : own.name);
    MEM_W(4, S32(words.table + words.ours * 8)) = wide;
    uint32_t cursor = uint32_t(ctx->r4);
    put(rdram, cursor, Extensions[0], Extensions[1]);
    put(rdram, cursor, Beyond[0], Beyond[1]);
    ctx->r4 = S32(cursor);
}

constexpr int32_t Row = 9 * 18; // Below the nine of the game.

// The game has just drawn the panels of its rows,
extern "C" void wr64_crater_menu_panel(uint8_t* rdram, recomp_context* ctx) {
    if (!menu(rdram) || !ready(rdram)) return;
    ctx->r4 = ctx->r16; ctx->r5 = 0; ctx->r6 = 0x1C; ctx->r7 = 0x35 + Row;
    MEM_W(0x10, ctx->r29) = 0x76; MEM_W(0x14, ctx->r29) = 0x10;
    func_80094338(rdram, ctx);
    ctx->r16 = ctx->r2;
}
// and here their names.
extern "C" void wr64_crater_menu_row(uint8_t* rdram, recomp_context* ctx) {
    if (!menu(rdram) || !ready(rdram)) return;
    const auto more = [&](int index, int32_t value) { MEM_W(0x10 + index * 4, ctx->r29) = value; };
    ctx->r4 = ctx->r16; ctx->r5 = selected.load(std::memory_order_relaxed) ? 6 : 0; ctx->r6 = ctx->r7 = 0x80;
    for (int i = 0; i < 10; ++i) more(i, i % 4 == 0 && i < 9 ? 0x80 : 0xFF);
    func_801E946C(rdram, ctx);
    ctx->r4 = ctx->r2; ctx->r5 = 1; ctx->r6 = Small.ours; ctx->r7 = 0x1C + (0x76 - int32_t(CraterNameWidth)) / 2;
    more(0, 0x38 + Row); more(1, 0);
    func_801E3EE0(rdram, ctx);
    uint32_t cursor = uint32_t(ctx->r2);
    put(rdram, cursor, Within[0], Within[1]);
    ctx->r16 = S32(cursor);
}

// The model of the course beside them: the last eleven commands draw it, four
// lists and what lies between. Ours takes the places of all but the last two.
extern "C" void wr64_crater_menu_map(uint8_t* rdram, uint32_t end) {
    if (!selected.load(std::memory_order_relaxed) || !menu(rdram) || !ready(rdram)) return;
    uint32_t at = end - 11 * 8;
    constexpr std::array<uint8_t, 11> Native{0x06, 0xB6, 0x06, 0xB7, 0xE7, 0xB9, 0x06, 0xB6, 0x06, 0xE7, 0xED};
    for (uint32_t i = 0; i < Native.size(); ++i) if (uint32_t(MEM_W(0, S32(at + i * 8))) >> 24 != Native[i]) return;
    put(rdram, at, Extensions[0], Extensions[1]);
    put(rdram, at, Beyond[0], Beyond[1]);
    put(rdram, at, 0x06000000, own.land);
    put(rdram, at, 0x06000000, own.lap);
    put(rdram, at, Within[0], Within[1]);
    put(rdram, at, 0xB6000000, 0x00020000);
    for (int i = 0; i < 3; ++i) put(rdram, at, 0xE7000000, 0);
}
