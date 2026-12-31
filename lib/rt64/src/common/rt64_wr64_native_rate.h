#pragma once

#include <array>
#include <cstdint>

namespace RT64 {
    // The game's own rate from how many vertical blanks its last pictures took.
    // Its steps drift against the blanks, so now and then one takes a blank more
    // or less. Asking for three equal ones each time gave up the rate, and with
    // it the pictures in between, for three steps after every such slip.
    struct Wr64NativeRate {
        uint32_t held = 0; // Blanks per picture when they last agreed.

        // Zero while the rate is unknown.
        uint32_t of(const std::array<uint32_t, 3> &factors) {
            const uint32_t FullRate = 60; // TODO: PAL support.
            const uint32_t sum = factors[0] + factors[1] + factors[2];
            const bool known = factors[0] != 0 && factors[1] != 0 && factors[2] != 0;
            if (known && factors[0] == factors[1] && factors[1] == factors[2]) held = factors[0];
            // Slips cancel out; another rate does not.
            else if (!known || sum + 1 < held * 3 || sum > held * 3 + 1) return 0;
            return FullRate / held;
        }
    };
}
