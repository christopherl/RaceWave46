#pragma once

#include "rt64_wr64_course_water.h"

namespace RT64 {
    inline Wr64PerCourse<bool> wr64SkyDetailSetting{ true };
    inline void setWr64SkyDetail(uint32_t course, bool enabled) { wr64SkyDetailSetting.set(course, enabled); }
    inline bool wr64SkyDetailEnabled(uint32_t course) { return wr64SkyDetailSetting.get(course); }
}
