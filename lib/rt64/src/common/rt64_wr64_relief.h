#pragma once

#include <algorithm>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    // How strongly light picks out rivets, seams and rust, one is the usual amount.
    inline Wr64PerCourse<float> wr64ReliefSetting{ 0.0f };
    inline void setWr64Relief(uint32_t course, double percent) {
        wr64ReliefSetting.set(course, float(std::clamp(percent, 0.0, 200.0) / 100.0));
    }
}
