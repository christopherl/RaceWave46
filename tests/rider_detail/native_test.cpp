#include <cmath>
#include "wr64_rider_detail.hpp"
#include "wr64_rider_geometry.hpp"
#include "recomp.h"
#include "librecomp/addresses.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C" {
void func_80095CE8(uint8_t*, recomp_context*);
void baseline_func_80095CE8(uint8_t*, recomp_context*);
void Mio0_Decompress(uint8_t*, recomp_context*);
}
namespace {
constexpr uint32_t Native = 0x800000, Heap = 0x1000000, HeapBytes = 16u << 20, Total = Heap + HeapBytes;
constexpr uint32_t Segment8 = 0x80200000, Compressed = 0x80600000, Stack = 0x807FF000;
using Ram = std::vector<uint8_t>;
using Command = std::array<uint32_t, 2>;
using wr64::rider_geometry::Triangle;
std::vector<uint8_t> rom;
unsigned allocations = 0;
void require(bool good, const std::string& reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason.c_str()); std::exit(1); } }
uint32_t get(uint8_t* rdram, uint32_t p) { return MEM_W(0, S32(p)); }
void put(uint8_t* rdram, uint32_t p, uint32_t v) { MEM_W(0, S32(p)) = v; }
void copy(uint8_t* rdram, uint32_t to, uint32_t from, uint32_t size) {
    require(from + size <= rom.size(), "ROM range");
    for (uint32_t i = 0; i < size; ++i) MEM_B(i, gpr(S32(to))) = int8_t(rom[from + i]);
}
void context(recomp_context& ctx) { ctx = {}; ctx.r29 = S32(Stack); ctx.f_odd = &ctx.f0.u32h; }

struct Drawn { std::vector<Command> state; std::vector<size_t> at; std::vector<Triangle> triangles; };
// Follows a list the way the renderer does, including the extended jump.
void walk(uint8_t* rdram, uint32_t address, Drawn& out, bool& extended, unsigned depth = 0) {
    require(depth < 3, "nesting");
    std::array<wr64::rider_geometry::Vertex, 51> cache{};
    const auto resolve = [&](uint32_t p) {
        if (extended && (p & 0x80000000)) { require(p >= 0x80000000 + Heap && p < 0x80000000 + Total, "extended range"); return p; }
        require((p >> 24) == 8, "segment 8 reference");
        return Segment8 + (p & 0xFFFFFF);
    };
    for (unsigned i = 0;; ++i, address += 8) {
        require(i < 20000, "terminated list");
        const Command c{get(rdram, address), get(rdram, address + 4)};
        const auto op = c[0] >> 24;
        const auto draw = [&](uint32_t a, uint32_t b, uint32_t d) {
            out.at.push_back(out.state.size());
            out.triangles.push_back({cache.at((a & 255) / 5), cache.at((b & 255) / 5), cache.at((d & 255) / 5)});
        };
        if (op == 0xB8) return;
        if (c[0] == 0x00525464) { require(c[1] == 0x10000064, "enable"); continue; }
        if (c[0] == 0x6400002C) { extended = c[1] & 1; continue; }
        if (op == 6) { walk(rdram, resolve(c[1]), out, extended, depth + 1); continue; }
        if (op == 4) {
            const uint32_t count = (c[0] >> 9) & 127, first = (c[0] >> 16 & 255) / 5, p = resolve(c[1]);
            for (uint32_t v = 0; v < count; ++v) {
                auto& o = cache.at(first + v);
                const uint32_t q = p + v * 16, a = get(rdram, q), b = get(rdram, q + 4), t = get(rdram, q + 8), n = get(rdram, q + 12);
                o = {{int16_t(a >> 16), int16_t(a), int16_t(b >> 16)}, uint16_t(b), {int16_t(t >> 16), int16_t(t)},
                    {int8_t(n >> 24), int8_t(n >> 16), int8_t(n >> 8)}, uint8_t(n)};
            }
        } else if (op == 0xBF) draw(c[1] >> 16, c[1] >> 8, c[1]);
        else if (op == 0xB1) { draw(c[0] >> 16, c[0] >> 8, c[0]); draw(c[1] >> 16, c[1] >> 8, c[1]); }
        else if (op == 0xB5) { draw(c[1] >> 24, c[1] >> 16, c[1] >> 8); draw(c[1] >> 24, c[1] >> 8, c[1]); }
        else out.state.push_back(c);
    }
}
}
void* recomp::alloc(uint8_t* rdram, size_t size) {
    ++allocations; require(size <= HeapBytes - 16, "arena fits its heap"); return rdram + Heap + 8;
}
int main(int argc, char** argv) {
    // Modes are independent, so each runs as its own test.
    require(argc == 4 && argv[2][0] >= '0' && argv[2][0] <= '4' && !argv[2][1], "ROM path, load mode 0-4 and first slot");
    const uint32_t firstSlot = std::strtoul(argv[3], nullptr, 10);
    require(firstSlot == 0 || (firstSlot == 4 && argv[2][0] == '3'), "first slot");
    const uint32_t mode = uint32_t(argv[2][0] - '0');
    std::ifstream file(argv[1], std::ios::binary);
    rom.assign(std::istreambuf_iterator<char>(file), {});
    require(rom.size() == 0x800000, "ROM size");
    Ram ram(Total), native;
    auto* rdram = ram.data();
    copy(rdram, 0x80046800, 0x1000, 0x800DFFA8 - 0x80046800);
    // The loader reads jump tables compiled into the host code, not RDRAM.
    unsigned files = 0, parts = 0;
    size_t before = 0, after = 0;
    {
        const uint32_t offsets = mode == 2 || mode == 3 ? 0x800DABA0 : mode == 4 ? 0x800DABC0 : 0x800DAB90;
        const uint32_t slots = mode == 1 ? 2 : mode == 3 ? 8 : 4;
        put(rdram, 0x801CE73C, mode);
        for (uint32_t slot = firstSlot; slot < std::min(slots, firstSlot + 4); ++slot) for (uint32_t rider = 0; rider < 4; ++rider)
        for (uint32_t distant = 0; distant < 2; ++distant) for (int pass = 0; pass < 2; ++pass) {
            const uint32_t index = rider + (slot >= 4 ? 4 : 0); // As in func_80096960.
            const std::string where = "mode " + std::to_string(mode) + " slot " + std::to_string(slot) + " file " +
                std::to_string(index) + " distant " + std::to_string(distant);
            const uint32_t record = 0x800DABD0 + (index + distant * 8) * 16;
            const uint32_t start = get(rdram, record), end = get(rdram, record + 4), relocation = get(rdram, offsets + slot * 4);
            const uint32_t base = Segment8 + (relocation & 0xFFFFFF);
            copy(rdram, Compressed, start, end - start);
            recomp_context ctx; context(ctx);
            ctx.r4 = S32(Compressed); ctx.r5 = S32(base);
            Mio0_Decompress(rdram, &ctx);
            put(rdram, 0x801CE740 + slot * 4, (index << 16) | distant);
            const Ram loaded = ram;
            context(ctx); ctx.r4 = S32(base); ctx.r5 = slot;
            baseline_func_80095CE8(rdram, &ctx);
            native = ram;
            ram = loaded;

            wr64::rider_detail::set_enabled(false);
            context(ctx); ctx.r4 = S32(base); ctx.r5 = slot;
            func_80095CE8(rdram, &ctx);
            require(ram == native, where + ": Original changed memory");
            ram = loaded;

            wr64::rider_detail::set_enabled(true);
            recomp_context enhanced; context(enhanced); enhanced.r4 = S32(base); enhanced.r5 = slot;
            func_80095CE8(rdram, &enhanced);
            require(enhanced.r29 == ctx.r29 && enhanced.r23 == ctx.r23 && enhanced.r16 == ctx.r16, where + ": registers");
            if (pass) require(std::equal(ram.begin() + Heap, ram.end(), native.begin() + Heap), where + ": a reload reuses its smoothed model");

            std::vector<bool> allowed(Native);
            for (uint32_t level = distant; level <= distant * 2; ++level) for (uint32_t part = 0; part < 12; ++part) {
                const uint32_t p = (get(rdram, 0x800DACD0 + (index * 3 + level) * 0x44 + part * 4) & 0xFFFFFF) + base;
                for (uint32_t i = 0; i < 40; ++i) allowed[(p + i) & 0x7FFFFF] = true;
                Drawn original, smooth;
                bool extended = false;
                walk(native.data(), p, original, extended);
                require(!extended && get(rdram, p) == 0x00525464, where + ": part " + std::to_string(part) + " kept its native model");
                walk(rdram, p, smooth, extended);
                require(!extended, where + ": extended addressing closed");
                require(original.state == smooth.state, where + ": texture and render state preserved in order");
                // Patches stay under the state of their source triangle.
                const auto refined = wr64::rider_geometry::refine(original.triangles, part);
                if (part >= 4 && part <= 10 && part != 8) {
                    // Bodies must not fold into themselves; slivers may tip by rounding.
                    double folded = 0, area = 0;
                    for (const auto& patch : refined) for (const auto& triangle : patch) {
                        double e[2][3], facing = 0;
                        for (int k = 0; k < 3; ++k) for (int i = 0; i < 2; ++i) e[i][k] = triangle[i + 1].position[k] - triangle[0].position[k];
                        const double c[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
                        for (const auto& corner : triangle) for (int k = 0; k < 3; ++k) facing += c[k] * corner.normal[k];
                        const double size = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                        area += size; if (facing < 0) folded += size;
                    }
                    require(folded <= area * 0.002, where + ": part " + std::to_string(part) + " folds into itself");
                }
                size_t cursor = 0;
                for (size_t t = 0; t < refined.size(); ++t) for (const auto& triangle : refined[t]) {
                    if (triangle[0] == triangle[1] || triangle[1] == triangle[2] || triangle[2] == triangle[0]) continue;
                    require(cursor < smooth.triangles.size() && smooth.triangles[cursor] == triangle &&
                        smooth.at[cursor] == original.at[t], where + ": patch content and state");
                    ++cursor;
                }
                require(cursor == smooth.triangles.size(), where + ": no extra triangles");
                before += original.triangles.size(); after += cursor; ++parts;
            }
            for (uint32_t i = 0; i < Native; ++i)
                if (ram[i] != native[i]) require(allowed[i], where + ": native memory changed outside a list start");
            for (uint32_t i = Native; i < Heap; ++i) require(ram[i] == native[i], where + ": wrote below its allocation");
            ++files;
        }
    }
    require(allocations == 1, "one arena for the whole session");
    uint32_t used = Total;
    while (used > Heap && !ram[used - 1]) --used;
    std::printf("arena used: %u of 14680064 bytes\n", used - Heap);
    std::printf("%u native loads, %u parts, %zu -> %zu triangles\n", files, parts, before, after);
}
