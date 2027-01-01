#include "wr64_crater_menu.hpp"
#include "wr64_crater.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>
#include <vector>

namespace ultramodern { std::filesystem::path get_save_file_path(); }

namespace {
template<class T> T read(const uint8_t* ram, uint32_t address) {
    T value;
    std::memcpy(&value, ram + ((address & 0x7FFFFFu) ^ (sizeof(T) == 2 ? 2u : 0u)), sizeof(value));
    return value;
}
template<class T> void write(uint8_t* ram, uint32_t address, T value) {
    std::memcpy(ram + ((address & 0x7FFFFFu) ^ (sizeof(T) == 2 ? 2u : 0u)), &value, sizeof(value));
}

constexpr uint32_t Host = wr64::crater::Host, HostRow = 3, Rows = 9;
constexpr uint32_t Screen = 0x800DAB24, Selection = 0x800DA9D0, CourseOfRow = 0x800DAAD8;
// While Course Select is loaded.
constexpr uint32_t CourseOpen = 0x802C7558, DifficultyOpen = 0x802C757C, FirstRow = 0x802C76A4, ShownRow = 0x802C76A8, Pad = 0x802C76B0;
constexpr uint32_t Pressed = 0x801CE65A, PadBytes = 28;
constexpr uint16_t Up = 0x800, Down = 0x400, Others = 0xF000; // The others confirm or go back.

// The host's best: three races, one lap, the reverse course, the laps of the best race.
struct Table { uint32_t address, words; };
constexpr std::array Tables = {Table{0x801C1FF0 + Host * 60, 15}, Table{0x801C22C0 + Host * 20, 5}, Table{0x801C23B0 + Host * 20, 5}, Table{0x801C24A0 + Host * 36, 9}};
constexpr size_t Words = 34;
using Times = std::array<uint32_t, Words>;

constexpr uint32_t Nobody = 0x2D2D2D00; // "---"
constexpr Times Unset = {
    125000, 0, 0, 0, Nobody, 135000, 0, 0, 0, Nobody, 150000, 0, 0, 0, Nobody,
    41000, 0, 0, 0, Nobody,
    180000, 0, 0, 0, Nobody,
    41600, 83300, 0, 0, 0, 0, 0, 0, 0};
constexpr std::array<uint32_t, 2> Magic = {0x57523634, 0x43525431}; // WR64 CRT1

struct {
    std::filesystem::path file;
    bool loaded = false, swapped = false, held = false;
    Times own{}, host{}, stored{};
    std::array<int32_t, 5> open{}; // The host's row and its difficulties, as saved progress has them.
} state;

Times take(const uint8_t* ram) {
    Times times; size_t i = 0;
    for (const Table& table : Tables) for (uint32_t k = 0; k < table.words; ++k) times[i++] = read<uint32_t>(ram, table.address + k * 4);
    return times;
}
void give(uint8_t* ram, const Times& times) {
    size_t i = 0;
    for (const Table& table : Tables) for (uint32_t k = 0; k < table.words; ++k) write(ram, table.address + k * 4, times[i++]);
}
uint32_t sum(const Times& times) {
    uint32_t hash = 2166136261u;
    for (uint32_t word : times) hash = (hash ^ word) * 16777619u;
    return hash;
}
std::filesystem::path file() {
    if (!state.file.empty()) return state.file;
    auto path = ultramodern::get_save_file_path();
    if (path.empty() || !path.is_absolute() || path.filename().empty()) return {};
    path.replace_extension(); path += ".crater";
    return path;
}
void load() {
    if (state.loaded) return;
    state.loaded = true;
    state.own = state.stored = Unset;
    const auto path = file();
    if (path.empty()) return;
    std::array<uint32_t, Words + 3> raw{};
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(raw.data()), sizeof(raw)) || raw[0] != Magic[0] || raw[1] != Magic[1]) return;
    Times times;
    std::memcpy(times.data(), raw.data() + 2, sizeof(times));
    if (raw.back() == sum(times)) state.own = state.stored = times;
}
void store() {
    if (state.own == state.stored) return;
    const auto path = file();
    if (path.empty()) return;
    std::array<uint32_t, Words + 3> raw{Magic[0], Magic[1]};
    std::memcpy(raw.data() + 2, state.own.data(), sizeof(state.own));
    raw.back() = sum(state.own);
    auto pending = path; pending += ".tmp";
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    {
        std::ofstream out(pending, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(raw.data()), sizeof(raw));
        out.flush();
        if (!out) { std::fprintf(stderr, "[crater] The best times could not be saved.\n"); return; }
    }
    std::filesystem::rename(pending, path, error);
    if (error) std::fprintf(stderr, "[crater] The best times could not be saved.\n");
    else state.stored = state.own;
}
void swap(uint8_t* ram, bool crater) {
    if (crater == state.swapped) return;
    if (crater) { load(); state.host = take(ram); give(ram, state.own); }
    else { state.own = take(ram); give(ram, state.host); store(); }
    state.swapped = crater;
}

// The host's row is open while the crater stands in for it, forward and at one difficulty.
void hold(uint8_t* ram) {
    if (!state.held) {
        state.open[0] = read<int32_t>(ram, CourseOpen + Host * 4);
        for (uint32_t i = 0; i < 4; ++i) state.open[i + 1] = read<int32_t>(ram, DifficultyOpen + Host * 16 + i * 4);
        state.held = true;
    }
    write<int32_t>(ram, CourseOpen + Host * 4, 1);
    for (uint32_t i = 0; i < 4; ++i) write<int32_t>(ram, DifficultyOpen + Host * 16 + i * 4, i == 0);
}
void release(uint8_t* ram) {
    if (!state.held) return;
    write(ram, CourseOpen + Host * 4, state.open[0]);
    for (uint32_t i = 0; i < 4; ++i) write(ram, DifficultyOpen + Host * 16 + i * 4, state.open[i + 1]);
    state.held = false;
}
bool chosen() { return wr64::crater::selected.load(std::memory_order_relaxed); }
}

namespace wr64::crater {
void set_times_file(std::filesystem::path path) { state = {}; state.file = std::move(path); }

bool menu(const uint8_t* ram) {
    return ram && read<int32_t>(ram, 0x801CE638) == 5 && read<int32_t>(ram, 0x801CE608) == 0 && read<int16_t>(ram, 0x801CE60C) == 1;
}
bool racing(const uint8_t* ram) { return chosen() && read<int32_t>(ram, Screen) > 20; }
void menu_tick(uint8_t* ram, bool starting) {
    const int32_t screen = read<int32_t>(ram, Screen);
    if (screen < 20 && !starting && chosen()) {
        // Back before Course Select: the host's row may not be open to who left from it.
        selected.store(false);
        state.held = false;
        if (read<uint32_t>(ram, Selection) == HostRow) write<int32_t>(ram, Selection, 1);
    }
    swap(ram, chosen() && screen >= 20);
}
}

// Course Select has just worked out what is open.
extern "C" void wr64_crater_menu_open(uint8_t* ram) {
    state.held = false;
    if (!chosen()) return;
    if (!wr64::crater::menu(ram)) { wr64::crater::selected.store(false); return; }
    write<uint32_t>(ram, Selection, HostRow);
    hold(ram);
}

// Before the game looks at a press in the list of courses. It moves by itself;
// we only see to it that it lands on the host's row for the crater, and beyond it.
extern "C" void wr64_crater_menu_input(uint8_t* ram) {
    if (!wr64::crater::menu(ram)) return;
    if (chosen()) hold(ram);
    const uint32_t pad = read<uint32_t>(ram, Pad);
    if (pad >= 4) return;
    const uint16_t pressed = read<uint16_t>(ram, Pressed + pad * PadBytes);
    if ((pressed & Others) || !(pressed & (Up | Down))) return;
    const bool up = pressed & Up;
    if (chosen()) {
        release(ram);
        wr64::crater::selected.store(false);
        write<uint32_t>(ram, Selection, up ? Rows : Rows - 1); // On to the last or around to the first.
    } else {
        const int32_t from = read<int32_t>(ram, Selection), first = read<int32_t>(ram, FirstRow);
        for (int32_t row = first; row < int32_t(Rows); ++row) {
            if (up ? row >= from : row <= from) continue;
            const uint32_t course = read<uint32_t>(ram, CourseOfRow + uint32_t(row) * 4);
            if (course < Rows && read<int32_t>(ram, CourseOpen + course * 4) != 0) return;
        }
        wr64::crater::selected.store(true);
        hold(ram);
        write<uint32_t>(ram, Selection, up ? HostRow + 1 : HostRow - 1);
    }
    write<int32_t>(ram, ShownRow, -1); // The same row can be another course now.
}

// Which row is lit, and whether one is open; the host's look as if the crater were not there.
extern "C" uint32_t wr64_crater_menu_lit(const uint8_t* ram, uint32_t row) {
    return chosen() && wr64::crater::menu(ram) ? 0xFFFFFFFFu : row;
}
extern "C" uint32_t wr64_crater_menu_shows_open(uint32_t row, uint32_t open) {
    return row == HostRow && state.held ? uint32_t(state.open[0]) : open;
}

// Saving the best of a course. The crater's go to their own file, never to the cartridge.
extern "C" int wr64_crater_keeps_times(uint8_t* ram, uint32_t course) {
    if (!state.swapped || course != Host) return 0;
    state.own = take(ram);
    store();
    return 1;
}
// The whole save is about to be written: it holds the host's times, not ours.
extern "C" void wr64_crater_before_save(uint8_t* ram) { swap(ram, false); }
