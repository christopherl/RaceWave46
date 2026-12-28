#pragma once

#include <atomic>

namespace RT64 {
    // Written by the settings UI, read once per presented frame.
    inline std::atomic<bool> wr64FxaaSetting{false};

    inline void setWr64Fxaa(bool enabled) {
        wr64FxaaSetting.store(enabled, std::memory_order_relaxed);
    }

    inline bool getWr64Fxaa() {
        return wr64FxaaSetting.load(std::memory_order_relaxed);
    }
}
