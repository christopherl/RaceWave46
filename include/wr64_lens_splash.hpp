#pragma once

#include <cstdint>

#include "wr64_game_rumble.hpp"

namespace wr64::lens_splash {
// Once per game step, on the game thread: water on the camera after a landing
// that slaps the craft down.
void step(const uint8_t* rdram, const rumble::Samples& samples);
}
