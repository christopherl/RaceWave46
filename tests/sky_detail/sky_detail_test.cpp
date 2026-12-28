#include "rt64_wr64_sky_detail.h"

#include <cstdlib>
#include <iostream>
#include <limits>

static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

int main() {
    // Coordinates that jump back by whole tiles must drift on without a jump.
    RT64::Wr64CloudDrift drift;
    double before = 0;
    for (int i = 0; i < 5000; ++i) {
        const double u = i * 0.37, v = -i * 0.21;
        const auto whole = drift.advance(std::fmod(u, 64.0), std::fmod(v, 32.0));
        const double now = std::fmod(u, 64.0) + whole[0];
        require(std::abs(now - u) < 1e-6 && std::abs(std::fmod(v, 32.0) + whole[1] - v) < 1e-6, "continuous drift");
        require(i == 0 || std::abs(now - before - 0.37) < 1e-6, "even drift");
        before = now;
    }
    const auto kept = drift.advance(std::numeric_limits<double>::quiet_NaN(), 0);
    require(std::isfinite(kept[0]) && std::isfinite(kept[1]), "bad input leaves the drift alone");
    require(RT64::wr64SkyDetailEnabled(), "on by default");
    RT64::setWr64SkyDetail(false);
    require(!RT64::wr64SkyDetailEnabled(), "can be turned off");
    std::cout << "PASS\n";
}
