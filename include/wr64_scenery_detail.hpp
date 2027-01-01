#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace wr64::scenery_detail {
// Read when a course loads; a course already on screen is not changed.
void set_enabled(uint32_t course, bool enabled);
// Courses that have models of their own.
constexpr bool available(uint32_t course) { return course <= 2 || (course >= 4 && course <= 7); }
// After the native loader has unpacked and set up a course.
void course_loaded(uint8_t* rdram);
// Once for each step of the water.
void step(uint8_t* rdram);
// A display list of the course to draw over its water, or zero: the game draws the
// water after all scenery, so mist among the scenery would vanish below it.
inline std::atomic<uint32_t> overWater{0};
// Waves of the course's own, in units, for each cell of the water; false without any.
bool surge(std::vector<float>& cells);
// Where its waves are white, from zero to one; as of the last call of surge.
const std::vector<float>& surge_foam();
// Whether the crater stands in the place of its host, whose animals stay away.
inline std::atomic<bool> cratered{false};
// Drop references to RDRAM once the runtime has stopped.
void forget();
// Whether the course has painted plants for the wind to move.
constexpr bool sways(uint32_t course) { return course < 9 && course != 5 && course != 8; }
}
