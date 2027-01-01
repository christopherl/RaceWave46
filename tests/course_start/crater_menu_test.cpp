#include "wr64_crater_menu.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace ultramodern { std::filesystem::path get_save_file_path() { return {}; } }
extern "C" {
void wr64_crater_menu_open(uint8_t*);
void wr64_crater_menu_input(uint8_t*);
uint32_t wr64_crater_menu_lit(const uint8_t*, uint32_t);
uint32_t wr64_crater_menu_shows_open(uint32_t, uint32_t);
int wr64_crater_keeps_times(uint8_t*, uint32_t);
void wr64_crater_before_save(uint8_t*);
}

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

int main() {
    using namespace wr64::crater;
    const auto file = std::filesystem::temp_directory_path() / "wr64_crater_menu_test.crater";
    std::filesystem::remove(file);
    set_times_file(file);

    std::vector<uint8_t> ram(0x800000);
    const auto word = [&](uint32_t a) -> int32_t& { return *reinterpret_cast<int32_t*>(ram.data() + (a & 0x7FFFFF)); };
    const auto half = [&](uint32_t a) -> uint16_t& { return *reinterpret_cast<uint16_t*>(ram.data() + ((a & 0x7FFFFF) ^ 2)); };
    constexpr int Courses[] = {0, 1, 2, 4, 3, 5, 6, 8, 7};
    const auto openAll = [&](bool host) {
        for (int c = 0; c < 9; ++c) { word(0x802C7558 + c * 4) = c != 0 && c != 8 && (c != 4 || host); for (int d = 0; d < 4; ++d) word(0x802C757C + c * 16 + d * 4) = d < 2 && word(0x802C7558 + c * 4); }
    };
    for (int r = 0; r < 9; ++r) word(0x800DAAD8 + r * 4) = Courses[r];
    word(0x800DAB24) = 20; word(0x801CE638) = 5; half(0x801CE60C) = 1; word(0x802C76A4) = 1;
    const uint32_t best = 0x801C1FF0 + 240, lap = 0x801C22C0 + 80, back = 0x801C23B0 + 80, laps = 0x801C24A0 + 144;
    word(best) = 94610; word(lap) = 26868; word(back) = 180000; word(laps) = 32921;
    word(best - 4) = 11; word(best + 60) = 12; word(lap - 4) = 13; word(lap + 20) = 14; word(back + 20) = 15; word(laps + 36) = 16;

    // The game's own step through the list.
    const auto press = [&](uint16_t button) {
        half(0x801CE65A) = button;
        wr64_crater_menu_input(ram.data());
        if (button & 0xF000) return;
        int row = word(0x800DA9D0);
        if (button & 0x800) { if (--row < word(0x802C76A4)) row = 8; while (!word(0x802C7558 + word(0x800DAAD8 + row * 4) * 4)) if (--row < word(0x802C76A4)) row = 8; }
        else if (button & 0x400) { if (++row > 8) row = word(0x802C76A4); while (!word(0x802C7558 + word(0x800DAAD8 + row * 4) * 4)) if (++row > 8) row = word(0x802C76A4); }
        const bool changed = word(0x802C76A8) != row;
        word(0x800DA9D0) = word(0x802C76A8) = row;
        if (button) require(changed, "every step repaints");
        menu_tick(ram.data(), false);
    };
    for (bool host : {true, false}) {
        openAll(host);
        word(0x800DA9D0) = word(0x802C76A8) = 1;
        std::vector<int> seen;
        const auto here = [&] { return selected.load() ? 9 : word(0x800DA9D0); };
        for (int i = 0; i < 9; ++i) { seen.push_back(here()); press(0x400); press(0); }
        std::vector<int> expected; int row = 1;
        for (int i = 0; i < 9; ++i) { expected.push_back(row); do { row = row == 9 ? 1 : row + 1; } while (row != 9 && !(Courses[row] != 0 && Courses[row] != 8 && (Courses[row] != 4 || host))); }
        require(seen == expected, "down through all rows and around");
        std::vector<int> up;
        const int from = here();
        for (int i = 0; i < 9; ++i) { up.push_back(here()); press(0x800); press(0); }
        require(up[0] == from, "up starts there");
        while (here() != 1) { press(0x800); press(0); }
        press(0x800);
        require(here() == 9 && word(0x800DA9D0) == 3, "up from the first is the crater, which is the host's row");
        require(word(0x802C7558 + 16) == 1 && word(0x802C757C + 64) == 1 && word(0x802C757C + 68) == 0 && word(0x802C757C + 76) == 0, "open, one difficulty, not in reverse");
        require(wr64_crater_menu_lit(ram.data(), 3) == 0xFFFFFFFFu && wr64_crater_menu_shows_open(3, 1) == uint32_t(host) && wr64_crater_menu_shows_open(5, 1) == 1, "the host's own row looks as before");
        press(0x800);
        require(!selected.load() && word(0x802C7558 + 16) == int(host) && word(0x802C757C + 68) == int(host), "what is open comes back");
        require(wr64_crater_menu_lit(ram.data(), 3) == 3 && word(best) == 94610, "so do the times");
    }

    // A race on the crater.
    openAll(true); word(0x800DA9D0) = 1; press(0x800);
    require(selected.load() && word(best) == 125000 && word(lap) == 41000 && word(laps) == 41600, "times of its own");
    require(word(best - 4) == 11 && word(best + 60) == 12 && word(lap - 4) == 13 && word(lap + 20) == 14 && word(back + 20) == 15 && word(laps + 36) == 16, "of no other course");
    require(!racing(ram.data()), "the list keeps the host's name");
    press(0x8000);
    word(0x800DAB24) = 40; menu_tick(ram.data(), false);
    require(racing(ram.data()), "the race has the crater's");
    word(best) = 109518; word(lap) = 35800;
    require(!wr64_crater_keeps_times(ram.data(), 5) && wr64_crater_keeps_times(ram.data(), 4), "saved apart");
    require(std::filesystem::exists(file), "in a file");
    wr64_crater_before_save(ram.data());
    require(word(best) == 94610 && word(lap) == 26868, "the cartridge gets the host's");
    menu_tick(ram.data(), false);
    require(word(best) == 109518, "and the race goes on with the crater's");
    word(0x800DAB24) = 20; wr64_crater_menu_open(ram.data()); menu_tick(ram.data(), false);
    require(selected.load() && word(0x800DA9D0) == 3 && !racing(ram.data()), "still chosen afterwards");
    word(0x800DAB24) = 10; menu_tick(ram.data(), false);
    require(!selected.load() && word(best) == 94610 && word(lap) == 26868 && word(back) == 180000 && word(laps) == 32921 && word(0x800DA9D0) == 1, "gone with the menu");
    require(!wr64_crater_keeps_times(ram.data(), 4), "Drake Lake is saved as ever");

    // Another start of the game; then a file that is damaged.
    const auto choose = [&] { openAll(true); word(0x800DAB24) = 20; word(0x800DA9D0) = 1; press(0x800); };
    set_times_file(file); choose();
    require(word(best) == 109518 && word(lap) == 35800, "read back");
    word(0x800DAB24) = 3; menu_tick(ram.data(), false);
    std::filesystem::resize_file(file, 40);
    set_times_file(file); choose();
    require(word(best) == 125000, "a damaged file counts as none");
    word(0x800DAB24) = 3; menu_tick(ram.data(), false);

    // Not for two, nor in the other modes.
    word(0x800DAB24) = 20; half(0x801CE60C) = 2; word(0x800DA9D0) = 1; half(0x801CE65A) = 0x800;
    wr64_crater_menu_input(ram.data());
    require(!selected.load() && word(0x800DA9D0) == 1, "not with two players");
    selected.store(true); wr64_crater_menu_open(ram.data());
    require(!selected.load(), "nor carried over");
    // While a course is opened by name nothing is taken back.
    selected.store(true); word(0x800DAB24) = 3; menu_tick(ram.data(), true);
    require(selected.load() && word(best) == 94610, "a request stands");
    std::filesystem::remove(file);
    std::cout << "crater menu ok\n";
}
