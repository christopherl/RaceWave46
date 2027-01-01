#include "wr64_course_start.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include <filesystem>
namespace ultramodern { std::filesystem::path get_save_file_path() { return {}; } }
extern "C" void wr64_course_start_pads(uint8_t *ram);

static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

int main() {
    using wr64::course_start::find;
    require(find("marine") == 4 && find("Sunset Bay") == 2 && find("dolphin") == 0 && find("southern_island") == 8 && find("Volcanic Crater") == 9, "names");
    require(find("sun") == -1 && find("") == -1 && find("nowhere") == -1, "ambiguous and unknown names");

    std::vector<uint8_t> ram(0x800000);
    const auto word = [&](uint32_t a) -> int32_t & { return *reinterpret_cast<int32_t *>(ram.data() + (a & 0x7FFFFF)); };
    const auto pad = [&]() -> uint16_t & { return *reinterpret_cast<uint16_t *>(ram.data() + ((0x1542F0) ^ 2)); };
    pad() = 0x1234;
    wr64_course_start_pads(ram.data());
    require(pad() == 0x1234, "without a request the controller is left alone");

    wr64::course_start::request(4);
    word(0x800DAB24) = 20; // Course Select
    word(0x800DAAD8 + 16) = 3; // Its row 4 is Marine Fortress.
    bool confirmed = false;
    for (int i = 0; i < 60; ++i) {
        pad() = 0;
        wr64_course_start_pads(ram.data());
        if (pad() & 0x8000) { require(word(0x800DA9D0) == 4, "selected before confirming"); confirmed = true; }
    }
    require(confirmed && word(0x802C7558 + 12) == 1, "open and confirmed");
    word(0x800DAB24) = 40; // Racing
    pad() = 0x0042;
    wr64_course_start_pads(ram.data());
    require(pad() == 0x0042, "the player takes over on the course");
    word(0x800DAB24) = 20;
    wr64_course_start_pads(ram.data());
    require(pad() == 0x0042, "and keeps the menus afterwards");
    std::cout << "PASS\n";
}
