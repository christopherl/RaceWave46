#include "common/rt64_wr64_ocean_swell.h"

#include <chrono>
#include <cstdlib>
#include <iostream>

using RT64::Wr64OceanSwell;

static void require(bool value, const char *message) {
    if (!value) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}

int main() {
    Wr64OceanSwell::Sea sea;
    sea.choppiness = 0.0;
    Wr64OceanSwell round(sea);
    require(round.modes() > 1000, "a rich spectrum");
    const auto flat = round.update(3.0);
    double square = 0.0, step = 0.0, jump = 0.0;
    for (int row = 0; row < 384; ++row) for (int column = 0; column < 128; ++column) {
        const float own = flat[Wr64OceanSwell::cell(column, row)];
        square += own * own;
        // Neighbours across the skewed wrap must join as smoothly as inside.
        const double difference = std::fabs(own - flat[Wr64OceanSwell::cell(column + 1, row)]);
        (column == 127 ? jump : step) = std::max(column == 127 ? jump : step, difference);
        require(Wr64OceanSwell::cell(column + 128, row) == Wr64OceanSwell::cell(column, row + 128), "lattice identity");
    }
    const double rms = std::sqrt(square / flat.size());
    require(rms > sea.height * 0.6 && rms < sea.height * 1.5, "designed wave height");
    require(jump < step * 1.2, "no seam where the grid wraps");

    // Time moves the sea smoothly, at the speed of deep water.
    const auto before = round.update(10.0), after = round.update(10.0 + 1.0 / 20.0);
    double change = 0.0;
    for (size_t i = 0; i < before.size(); ++i) change = std::max(change, double(std::fabs(before[i] - after[i])));
    require(change > 0.2 && change < sea.height, "smooth motion between two steps");

    // Crests become higher than troughs are deep, and narrower.
    // The same sea without the shift has none of that lean.
    sea.choppiness = 1.0;
    Wr64OceanSwell pointed(sea);
    float highest = 0.0f;
    const auto lean = [&](Wr64OceanSwell &swell) {
        // Crests count by how sharply they bend, not by their height, which
        // this kind of wave leaves unchanged.
        double one = 0.0, two = 0.0, three = 0.0;
        for (int i = 0; i < 4; ++i) {
            const auto &sea = swell.update(i * 7.0);
            for (int row = 0; row < 384; ++row) for (int column = 0; column < 128; ++column) {
                const auto at = [&](int c, int r) { return double(sea[Wr64OceanSwell::cell(column + c, row + r)]); };
                require(std::isfinite(at(0, 0)), "finite heights");
                highest = std::max(highest, float(std::fabs(at(0, 0))));
                const double bend = 6.0 * at(0, 0) - at(1, 0) - at(-1, 0) - at(0, 1) - at(0, -1) - at(1, 1) - at(-1, -1);
                one += bend; two += bend * bend; three += bend * bend * bend;
            }
        }
        one /= 4 * 49152; two /= 4 * 49152; three /= 4 * 49152;
        return (three - 3.0 * one * two + 2.0 * one * one * one) / std::pow(two - one * one, 1.5);
    };
    const double skew = lean(pointed), plain = lean(round);
    std::cout << "skew " << skew << " round " << plain << " highest " << highest << '\n';
    require(skew > plain + 0.15, "pointed crests, flat troughs");
    require(highest < 100.0f, "inside the game's 16-bit range");

    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) pointed.update(i * 0.05);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200;
    std::cout << "PASS modes " << pointed.modes() << " rms " << rms << " step " << step << " seam " << jump << " change " << change
        << " skew " << skew << " highest " << highest << " ms " << ms << '\n';
}
