#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace RT64 {
    // Ground height from the course's own collision mesh, the one that stops
    // the boats. USA revision 1: the header at 801C3B40 describes a search grid
    // over triangles of 64 bytes each: a point, the normal and three edges.
    class Wr64SeaFloor {
        const uint8_t *ram_;
        int32_t x0_ = 0, sizeX_ = 0, z0_ = 0, sizeZ_ = 0, zMajorShift_ = 0, xMajorShift_ = 0, cellX_ = 0, cellZ_ = 0;
        uint32_t cells_ = 0, lists_ = 0, faces_ = 0;
        bool xMajor_ = false, valid_ = false;

        uint32_t word(uint32_t address) const { uint32_t v; std::memcpy(&v, ram_ + (address & 0x7FFFFCU), 4); return v; }
        // Halfwords are swapped inside host-order words.
        uint32_t half(uint32_t address) const { uint16_t v; std::memcpy(&v, ram_ + ((address & 0x7FFFFEU) ^ 2U), 2); return v; }
        float real(uint32_t address) const { float v; std::memcpy(&v, ram_ + (address & 0x7FFFFCU), 4); return v; }
        static bool pointer(uint32_t v) { return v >= 0x80000000U && v < 0x807F0000U; }

    public:
        static constexpr float None = -std::numeric_limits<float>::infinity();

        // ram: all 8 MiB of RDRAM.
        explicit Wr64SeaFloor(const uint8_t *ram) : ram_(ram) {
            if (!ram_) return;
            xMajor_ = half(0x801C3B40U) != 0;
            x0_ = int32_t(word(0x801C3B44U)); sizeX_ = int32_t(word(0x801C3B4CU));
            z0_ = int32_t(word(0x801C3B50U)); sizeZ_ = int32_t(word(0x801C3B58U));
            zMajorShift_ = int32_t(word(0x801C3B60U)); xMajorShift_ = int32_t(word(0x801C3B68U));
            cellX_ = int32_t(word(0x801C3B70U)); cellZ_ = int32_t(word(0x801C3B78U));
            cells_ = word(0x801C3B7CU); lists_ = word(0x801C3B80U); faces_ = word(0x801C3B84U);
            const auto shift = [](int32_t v) { return v >= 0 && v < 20; };
            valid_ = sizeX_ > 0 && sizeX_ < 100000 && sizeZ_ > 0 && sizeZ_ < 100000 && shift(cellX_) && shift(cellZ_) &&
                shift(zMajorShift_) && shift(xMajorShift_) && pointer(cells_) && pointer(lists_) && pointer(faces_);
        }
        bool valid() const { return valid_; }

        // Highest upward facing ground at a point, or None.
        float height(float x, float z) const {
            if (!valid_ || !std::isfinite(x) || !std::isfinite(z) || std::fabs(x) > 1e6f || std::fabs(z) > 1e6f) return None;
            const int32_t u = int32_t(x) - x0_, v = int32_t(z) - z0_;
            if (u < 0 || u >= sizeX_ || v < 0 || v >= sizeZ_) return None;
            const uint32_t cell = xMajor_ ? uint32_t(((u >> cellX_) << xMajorShift_) | (v >> cellZ_))
                : uint32_t(((v >> cellZ_) << zMajorShift_) | (u >> cellX_));
            uint32_t list = lists_ + half(cells_ + cell * 2U) * 2U;
            float best = None;
            for (int guard = 0; guard < 1024; ++guard) {
                list += 2U;
                const uint32_t entry = half(list);
                if (!entry) break;
                const uint32_t face = faces_ + (entry - 1U) * 64U;
                const float px = real(face), py = real(face + 4U), pz = real(face + 8U);
                const float nx = real(face + 12U), ny = real(face + 16U), nz = real(face + 20U);
                if (!(ny > 0.05f)) continue;
                const float dx = px - x, dz = pz - z, y = py + (nx * dx + nz * dz) / ny, dy = py - y;
                const auto edge = [&](uint32_t o) { return real(face + o) * dx + real(face + o + 4U) * dy + real(face + o + 8U) * dz; };
                const float third = edge(48U);
                // A little slack closes the hairline between two triangles.
                if (edge(24U) < -0.5f || edge(36U) < -0.5f || third > 0.5f || third < real(face + 60U) - 0.5f) continue;
                if (std::isfinite(y)) best = std::max(best, y);
            }
            return best;
        }
    };
}
