#include "common/rt64_wr64_ripple_spectrum.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
using namespace RT64;
static void require(bool good, const char *reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); } }
int main(int argc, char **argv) {
    using S = Wr64RippleSpectrum;
    S s, other;
    s.update(3.0);
    const auto first = s.texels(0, 0);
    for (int c = 0; c < S::Cascades; ++c) {
        const auto &t = s.texels(c, 0);
        double square = 0, mx = 0, mz = 0, curl = 0, scale = 0;
        const auto at = [&](int x, int z) { return t[size_t(z & 127) * S::Size + size_t(x & 127)]; };
        for (int z = 0; z < S::Size; ++z) for (int x = 0; x < S::Size; ++x) {
            const double sx = at(x, z)[0] / 32767.0, sz = at(x, z)[1] / 32767.0;
            square += sx * sx + sz * sz; mx += sx; mz += sz;
            // Slopes of one surface: walking around a loop returns to its height.
            double loop = 0; const int n = 8;
            for (int i = 0; i < n; ++i) loop += (at(x + i, z)[0] + at(x + i + 1, z)[0]) / 2.0 + (at(x + n, z + i)[1] + at(x + n, z + i + 1)[1]) / 2.0
                - (at(x + i, z + n)[0] + at(x + i + 1, z + n)[0]) / 2.0 - (at(x, z + i)[1] + at(x, z + i + 1)[1]) / 2.0;
            curl += loop * loop; scale += double(at(x, z)[0]) * at(x, z)[0] * n;
        }
        const double count = S::Size * S::Size, rms = std::sqrt(square / count);
        std::printf("cascade %d: rms %.4f, loop error %.3f\n", c, rms, std::sqrt(curl / scale));
        require(std::abs(rms / S::Layout[c].rms - 1) < 0.35, "slope strength as designed");
        require(std::abs(mx / count) < 1e-3 && std::abs(mz / count) < 1e-3, "no overall tilt");
        require(std::sqrt(curl / scale) < 0.35, "both slopes belong to one surface");
        const auto &last = s.texels(c, S::Mips - 1);
        require(last.size() == 1 && std::abs(last[0][2] / 32767.0 - square / count / 2) < 2e-3, "roughness survives the smallest mip");
    }
    other.update(3.0 + S::Period);
    require(other.texels(2, 0) == s.texels(2, 0) && other.texels(0, 0) == first, "loops with the clock and is repeatable");
    s.update(3.05);
    double moved = 0, size = 0;
    for (size_t i = 0; i < first.size(); ++i) { moved += std::abs(first[i][0] - s.texels(0, 0)[i][0]); size += std::abs(first[i][0]); }
    require(moved > 0 && moved < size * 0.4, "moves smoothly between frames");
    s.update(std::nan(""));
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) s.update(i * 0.0167);
    std::printf("%.3f ms per update\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200);
    if (argc > 1) {
        std::ifstream f(std::string(argv[1]) + "/Wr64WaterRipples.hlsli"); std::string t((std::istreambuf_iterator<char>(f)), {});
        char text[64];
        for (const auto &c : S::Layout) { std::snprintf(text, sizeof(text), "(%.1ff, %.2ff)", c.patch, c.rotation); require(t.find(text) != std::string::npos, "shader uses the same layout"); }
    }
    std::puts("ripple spectrum checks passed");
}
