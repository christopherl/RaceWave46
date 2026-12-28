#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "librecomp/config.hpp"
#include "common/rt64_wr64_course_water.h"

namespace wr64::frontend {

struct CourseWater {
    const char* key;
    const char* name;
    double detail; // Default Water Detail in percent.
};

// In the game's own course order; the index is the native course number.
// Drake Lake keeps the recommended strength its calm, mirroring water was
// made for. The last three courses keep their original water.
inline constexpr std::array<CourseWater, RT64::Wr64CourseCount> CourseWaters = {{
    {"dolphin_park", "Dolphin Park", 10.0},
    {"sunny_beach", "Sunny Beach", 10.0},
    {"sunset_bay", "Sunset Bay", 10.0},
    {"marine_fortress", "Marine Fortress", 95.0},
    {"drake_lake", "Drake Lake", 50.0},
    {"port_blue", "Port Blue", 25.0},
    {"twilight_city", "Twilight City", 0.0},
    {"southern_island", "Southern Island", 0.0},
    {"glacier_coast", "Glacier Coast", 0.0},
}};

inline constexpr const char* WaterCourseOptionId = "water_course";

inline std::string course_water_option(const char* property, uint32_t course) {
    return std::string(property) + "_" + CourseWaters[course].key;
}

// Only the rows of the selected course are shown.
inline void show_course_water_options(recomp::config::Config& config, uint32_t selected) {
    for (uint32_t course = 0; course < CourseWaters.size(); ++course) {
        for (const char* property : {"water_detail", "wave_roundness", "water_effects"})
            config.update_option_hidden(course_water_option(property, course), course != selected);
    }
}

// Earlier versions had one value for all courses. It carries over, except for
// Water Detail on the courses that have since received their own strength.
inline bool migrate_course_water_profile(nlohmann::json& profile) {
    if (!profile.is_object()) return false;
    bool changed = false;
    for (const char* property : {"water_detail", "wave_roundness", "water_effects"}) {
        const auto found = profile.find(property);
        if (found == profile.end() || !(found->is_number() || found->is_boolean())) continue;
        const nlohmann::json previous = *found;
        for (uint32_t course = 0; course < CourseWaters.size(); ++course) {
            const std::string id = course_water_option(property, course);
            if (profile.contains(id)) continue;
            const bool tuned = std::string(property) == "water_detail" && (course <= 3 || course == 5);
            profile[id] = tuned ? nlohmann::json(CourseWaters[course].detail) : previous;
            changed = true;
        }
    }
    return changed;
}

} // namespace wr64::frontend
