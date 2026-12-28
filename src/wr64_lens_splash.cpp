#include "wr64_lens_splash.hpp"

#include <cstring>

#include "common/rt64_wr64_lens.h"

namespace wr64::lens_splash {
namespace {
float real(const uint8_t* rdram, uint32_t address) {
    float value;
    std::memcpy(&value, rdram + (address & 0x7FFFFF), sizeof(value));
    return value;
}
}

void step(const uint8_t* rdram, const rumble::Samples& samples) {
    static RT64::Wr64LandingWatch watch;
    static int racer = -1;
    const rumble::BoatSample* player = nullptr;
    unsigned active = 0;
    for (const auto& sample : samples) if (sample.active) { player = &sample; ++active; }
    // Two players share one picture, and a paused game does not move.
    if (active != 1 || rdram == nullptr) { watch.reset(); return; }
    if (racer != player->racer) { watch.reset(); racer = player->racer; }
    // The hull is sampled at two points; their mean ignores its roll.
    const uint32_t boat = 0x80192690 + uint32_t(player->racer) * 0x1718;
    const float height = 0.5f * (real(rdram, boat + 0x94) + real(rdram, boat + 0xD4));
    const float strength = watch.step(height, player->sea_contacts);
    if (strength > 0.0f) RT64::wr64SplashLens(strength, RT64::wr64LensClock());
}
}
