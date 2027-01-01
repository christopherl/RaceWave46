#include "wr64_course_start.hpp"
#include "wr64_crater.hpp"
#include "wr64_crater_menu.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

namespace {
std::atomic<int> requested{ -1 };

template<class T> T read(const uint8_t *ram, uint32_t address) {
    T value;
    std::memcpy(&value, ram + ((address & 0x7FFFFFu) ^ (sizeof(T) == 2 ? 2u : 0u)), sizeof(value));
    return value;
}
template<class T> void write(uint8_t *ram, uint32_t address, T value) {
    std::memcpy(ram + ((address & 0x7FFFFFu) ^ (sizeof(T) == 2 ? 2u : 0u)), &value, sizeof(value));
}

constexpr uint16_t A = 0x8000, Start = 0x1000;
constexpr uint32_t Pads = 0x801542F0, Screen = 0x800DAB24, Selection = 0x800DA9D0, CourseOfRow = 0x800DAAD8;
constexpr uint32_t TitlePage = 0x802C6EE0, TitleRows = 0x802C6F0C; // While the title is loaded.
constexpr uint32_t CourseOpen = 0x802C7558, DifficultyOpen = 0x802C757C; // While Course Select is loaded.

constexpr uint32_t TwilightCity = 6;
constexpr int DrakeLake = 3, Crater = 9; // Rows; to the game the crater is Drake Lake.

// A press every `period` reads of the controllers, about 20 a second.
uint16_t press(int age, int first, int period, uint16_t button) {
    return age >= first && (age - first) % period < 3 ? button : 0;
}

std::string plain(std::string_view text) {
    std::string out;
    for (char c : text) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c >= 'a' && c <= 'z') out += c;
    }
    return out;
}
}

namespace wr64::course_start {
int find(std::string_view name) {
    static constexpr const char *Names[] = { "dolphinpark", "sunnybeach", "sunsetbay", "drakelake",
        "marinefortress", "portblue", "twilightcity", "glaciercoast", "southernisland", "volcaniccrater" };
    const std::string wanted = plain(name);
    int found = -1;
    if (!wanted.empty()) for (int row = 0; row < 10; ++row) {
        if (std::string_view(Names[row]).substr(0, wanted.size()) != wanted) continue;
        if (found >= 0) return -1;
        found = row;
    }
    return found;
}
void request(int row) {
    wr64::crater::selected.store(row == Crater);
    requested.store(row == Crater ? DrakeLake : row);
}
}

// Runs after the game has read the controllers and before it looks at them.
extern "C" void wr64_course_start_pads(uint8_t *ram) {
    const int row = requested.load(std::memory_order_relaxed);
    wr64::crater::menu_tick(ram, row >= 0);
    if (row < 0) return;
    static int32_t screen = -1, page = -1;
    static int age = 0;
    const int32_t now = read<int32_t>(ram, Screen);
    // The title: 0 before its menu opens, 1 the modes, 2 what follows them.
    int32_t shown = 0;
    if (now == 3) shown = read<int32_t>(ram, TitlePage) != 0 ? 2 : read<int32_t>(ram, TitleRows) != 0 ? 1 : 0;
    if (now != screen || shown != page) { screen = now; page = shown; age = 0; }
    else ++age;

    uint16_t buttons = 0, stick = 0; // The stick is X and Y, a signed byte each.
    if (now >= 40) {
        requested.store(-1); // On the course: the player takes over.
        return;
    }
    if (now == 0 || now == 2) buttons = press(age, 10, 12, Start); // Title and demo.
    else if (now == 3 && page == 0) buttons = press(age, 20, 15, Start);
    else if (now == 3 && page == 1) { // Time Trials is the row below Championship.
        stick = press(age, 14, 1000, 0x00B0);
        buttons = press(age, 28, 20, A);
    }
    else if (now == 20) {
        const uint32_t course = read<uint32_t>(ram, CourseOfRow + uint32_t(row) * 4);
        if (course < 9 && age >= 12) {
            // Open for this visit only; the saved progress is not touched.
            write<int32_t>(ram, CourseOpen + course * 4, 1);
            // Twilight City has no buoys and no start below Hard, the second one.
            const uint32_t easiest = DifficultyOpen + course * 16 + (course == TwilightCity ? 4 : 0);
            if (read<int32_t>(ram, easiest) == 0) write<int32_t>(ram, easiest, 1);
            if (course == TwilightCity) write<int32_t>(ram, DifficultyOpen + course * 16, 0);
            write<int32_t>(ram, Selection, row);
        }
        buttons = press(age, 24, 20, A);
    }
    else buttons = press(age, 15, 15, A);
    write<uint16_t>(ram, Pads, buttons);
    write<uint16_t>(ram, Pads + 2, stick);
}
