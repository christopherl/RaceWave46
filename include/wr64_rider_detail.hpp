#pragma once
#include "wr64_rider_detail.h"

namespace wr64::rider_detail {
// Read when rider models load; models already on screen are not changed.
void set_enabled(bool enabled);
bool enabled();
}
