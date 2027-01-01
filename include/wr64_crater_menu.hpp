#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>

// The volcanic crater as the tenth row of Course Select in Time Trials. To the
// game it is Drake Lake throughout; its own row, times and name stand in for
// that course's only as long as the crater is chosen.
namespace wr64::crater {
// Whether Drake Lake shows the crater. Read when a course loads.
inline std::atomic<bool> selected{false};
// Whether Course Select is open the way the crater can be raced: alone, in Time Trials.
bool menu(const uint8_t* ram);
// Whether a race on the crater is on, or what comes before and after it, and not the list of courses.
bool racing(const uint8_t* ram);
// At every read of the controllers. `starting`: a course is being opened by name.
void menu_tick(uint8_t* ram, bool starting);
// The file of the crater's own times. Empty: beside the game's save.
void set_times_file(std::filesystem::path path);
}
