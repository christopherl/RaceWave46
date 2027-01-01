#pragma once

#include <string_view>

// Opens one course in Time Trials without going through the menus by hand.
namespace wr64::course_start {
// Row of Course Select for a name such as "marine" or "Sunset Bay"; -1 if
// unknown or ambiguous. "volcanic crater" is a course of our own.
int find(std::string_view name);
void request(int row);
}
