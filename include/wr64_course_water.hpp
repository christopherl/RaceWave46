#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "librecomp/config.hpp"
#include "common/rt64_wr64_course_water.h"
#include "wr64_scenery_detail.hpp"

namespace wr64::frontend {

struct CourseWater {
    const char* key;
    const char* name;
    double detail; // Default Water Detail in percent.
    const char* mood; // What its own look shows; none where the storm has that part.
};

// In the game's own course order; the index is the native course number.
// Drake Lake keeps the recommended strength its calm, mirroring water was
// made for. The last three courses keep their original water.
inline constexpr std::array<CourseWater, RT64::Wr64CourseCount> CourseWaters = {{
    {"dolphin_park", "Dolphin Park", 10.0,
        "a tropical lagoon with nets of light in turquoise water"},
    {"sunny_beach", "Sunny Beach", 10.0,
        "crystal clear shallows with sunlight dancing on the sand"},
    {"sunset_bay", "Sunset Bay", 10.0,
        "golden light on the crests and amber troughs"},
    {"marine_fortress", "Marine Fortress", 95.0,
        nullptr},
    {"drake_lake", "Drake Lake", 50.0,
        "a still, dark mountain lake under drifting mist"},
    {"port_blue", "Port Blue", 25.0,
        "deep harbor blue with shimmering films of oil"},
    {"twilight_city", "Twilight City", 0.0,
        "black night water with the city's neon lights on it"},
    {"southern_island", "Southern Island", 0.0,
        "a reef that changes between emerald shallows and deep blue"},
    {"glacier_coast", "Glacier Coast", 0.0,
        "milky meltwater with drifting ice"},
}};

inline constexpr const char* WaterCourseOptionId = "water_course";

inline std::string course_water_option(const char* property, uint32_t course) {
    return std::string(property) + "_" + CourseWaters[course].key;
}

// Everything a course can set for itself.
inline constexpr std::array CourseProperties = {"water_mood", "water_detail", "wave_roundness", "water_effects",
    "sky_reflection", "course_light", "shadow_strength", "rain", "lightning", "sky_detail",
    "volume_clouds", "spray", "glow", "color_grade", "gloss", "relief", "wet_shore", "scenery_models", "wind", "light_shafts", "ocean"};

// The storm of Marine Fortress takes the place of a mood.
inline bool course_has_option(const char* property, uint32_t course) {
    if (std::string(property) == "scenery_models") return scenery_detail::available(course);
    if (std::string(property) == "wind") return scenery_detail::sways(course) || scenery_detail::available(course);
    // Dolphin Park and Marine Fortress have switches of their own.
    if (std::string(property) == "ocean") return course != 0 && course != 3;
    return std::string(property) != "water_mood" || CourseWaters[course].mood;
}

// Only the rows of the selected course are shown.
inline void show_course_water_options(recomp::config::Config& config, uint32_t selected) {
    for (uint32_t course = 0; course < CourseWaters.size(); ++course)
        for (const char* property : CourseProperties)
            if (course_has_option(property, course))
                config.update_option_hidden(course_water_option(property, course), course != selected);
}

// Earlier versions had one value for all courses. It carries over, except for
// Water Detail on the courses that have since received their own strength.
inline bool migrate_course_water_profile(nlohmann::json& profile) {
    if (!profile.is_object()) return false;
    bool changed = false;
    for (const char* property : {"water_detail", "wave_roundness", "water_effects", "sky_detail"}) {
        const auto found = profile.find(property);
        if (found == profile.end() || !(found->is_number() || found->is_boolean() || found->is_string())) continue;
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
