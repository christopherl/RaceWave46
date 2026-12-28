#pragma once

#include <atomic>

namespace RT64 {
    inline std::atomic_bool wr64SkyDetailSetting{ true };
    inline void setWr64SkyDetail(bool enabled) { wr64SkyDetailSetting.store(enabled, std::memory_order_relaxed); }
    inline bool wr64SkyDetailEnabled() { return wr64SkyDetailSetting.load(std::memory_order_relaxed); }
}
