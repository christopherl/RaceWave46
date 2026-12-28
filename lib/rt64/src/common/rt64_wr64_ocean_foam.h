#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace RT64 {
    // Foam on the ocean, one value per cell of the game's wave grid.
    struct Wr64OceanFoam {
        static constexpr int Columns = 128, Rows = 384;
        // The game's cell order; the lattice wraps askew.
        static size_t cell(int column, int row) {
            const int low = column & (Columns - 1);
            return size_t((((row + column - low) % Rows) + Rows) % Rows) * Columns + size_t(low);
        }
        std::vector<uint8_t> cells;
        std::array<float, 2> wind{};
        float drift = 0.0f; // Units per second along the wind.
        float storm = 0.0f; // Share of the dark storm look, 0 to 1.

        float at(float x, float z) const {
            if (cells.size() != size_t(Columns * Rows)) return 0.0f;
            const float down = z / 55.42562584f, across = x / 64.0f + down * 0.5f;
            const float c0 = std::floor(across), r0 = std::floor(down), u = across - c0, v = down - r0;
            const int c = int(c0), r = int(r0);
            const auto value = [&](int i, int j) { return float(cells[cell(c + i, r + j)]); };
            return u > v ? value(0, 0) * (1.0f - u) + value(1, 0) * (u - v) + value(1, 1) * v
                : value(0, 0) * (1.0f - v) + value(0, 1) * (v - u) + value(1, 1) * u;
        }
    };

    // Handed from the game's thread to the renderer; empty without the ocean.
    inline std::mutex wr64OceanFoamMutex;
    inline std::shared_ptr<const Wr64OceanFoam> wr64OceanFoamCurrent;
    inline void wr64PublishOceanFoam(std::shared_ptr<const Wr64OceanFoam> foam) {
        const std::scoped_lock lock(wr64OceanFoamMutex);
        wr64OceanFoamCurrent = std::move(foam);
    }
    inline std::shared_ptr<const Wr64OceanFoam> wr64CurrentOceanFoam() {
        const std::scoped_lock lock(wr64OceanFoamMutex);
        return wr64OceanFoamCurrent;
    }
    inline float wr64OceanStorm() {
        const std::scoped_lock lock(wr64OceanFoamMutex);
        return wr64OceanFoamCurrent ? wr64OceanFoamCurrent->storm : 0.0f;
    }
}
