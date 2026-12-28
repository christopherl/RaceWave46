#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace RT64 {
    // The clouds lie on one flat fan of seven vertices that follows the camera
    // and is put down elsewhere now and then. Its texture coordinates are a
    // plane over the world, so that plane, not a vertex, says how they moved.
    struct Wr64SkyChart {
        double x = 0, z = 0;                 // Reference point.
        std::array<double, 2> at0{}, dx{}, dz{}; // U and V there, and their slopes.

        std::array<double, 2> at(double px, double pz) const {
            return { at0[0] + dx[0] * (px - x) + dz[0] * (pz - z), at0[1] + dx[1] * (px - x) + dz[1] * (pz - z) };
        }

        // Least squares over the fan's corners. False when they are not one
        // plane, as when a coordinate overflowed within the fan.
        static bool fit(const double (*points)[4], size_t count, Wr64SkyChart &out) {
            if (count < 3) return false;
            double mean[4] = {};
            for (size_t i = 0; i < count; ++i) for (int c = 0; c < 4; ++c) {
                if (!std::isfinite(points[i][c])) return false;
                mean[c] += points[i][c] / double(count);
            }
            double xx = 0, xz = 0, zz = 0, ux[2] = {}, uz[2] = {};
            for (size_t i = 0; i < count; ++i) {
                const double px = points[i][0] - mean[0], pz = points[i][1] - mean[1];
                xx += px * px; xz += px * pz; zz += pz * pz;
                for (int c = 0; c < 2; ++c) {
                    ux[c] += px * (points[i][2 + c] - mean[2 + c]);
                    uz[c] += pz * (points[i][2 + c] - mean[2 + c]);
                }
            }
            const double determinant = xx * zz - xz * xz;
            if (!(determinant > 1.0) || determinant < 1e-6 * xx * zz) return false;
            out.x = mean[0]; out.z = mean[1];
            for (int c = 0; c < 2; ++c) {
                out.at0[c] = mean[2 + c];
                out.dx[c] = (ux[c] * zz - uz[c] * xz) / determinant;
                out.dz[c] = (uz[c] * xx - ux[c] * xz) / determinant;
            }
            for (size_t i = 0; i < count; ++i) {
                const auto uv = out.at(points[i][0], points[i][1]);
                if (std::abs(uv[0] - points[i][2]) > 0.25 || std::abs(uv[1] - points[i][3]) > 0.25) return false;
            }
            return true;
        }
    };

    // Change of the texture coordinates at any point since the previous native
    // frame, without whole tiles. A cut has no motion.
    struct Wr64SkyMotion {
        bool valid = false, cut = false;
        Wr64SkyChart now, before;

        std::array<double, 2> at(double x, double z) const {
            if (cut) return { 0.0, 0.0 };
            const auto a = now.at(x, z), b = before.at(x, z);
            return { a[0] - b[0], a[1] - b[1] };
        }
    };

    // Follows the layer below the camera, the one point where neither a new
    // position of the fan nor the height of the camera moves the clouds.
    struct Wr64CloudDrift {
        static constexpr double Tile[2] = { 64.0, 32.0 };
        // Ordinary drift stays near one texel per native frame.
        static constexpr double Cut = 8.0;
        Wr64SkyChart last, now;
        double lastWhole[2] = {}, whole[2] = {};
        bool known = false, seen = false;

        // Several draws of one frame compare with the same previous frame.
        void begin() {
            if (!seen) return;
            last = now;
            lastWhole[0] = whole[0]; lastWhole[1] = whole[1];
            known = true;
            seen = false;
        }

        Wr64SkyMotion advance(const Wr64SkyChart &chart, double cameraX, double cameraZ) {
            Wr64SkyMotion motion;
            motion.now = chart;
            motion.before = last;
            if (known) {
                const auto a = chart.at(cameraX, cameraZ), b = last.at(cameraX, cameraZ);
                double tiles[2];
                for (int c = 0; c < 2; ++c) {
                    tiles[c] = std::round((a[c] - b[c]) / Tile[c]) * Tile[c];
                    motion.before.at0[c] += tiles[c];
                    motion.cut = motion.cut || !(std::abs(a[c] - b[c] - tiles[c]) <= Cut);
                }
                for (int c = 0; c < 2; ++c) {
                    whole[c] = lastWhole[c] - tiles[c];
                    // Far out, floats would lose the fine structure. Start
                    // over where nobody can compare, or before that happens.
                    if ((motion.cut && std::abs(whole[c]) > 20000.0) || std::abs(whole[c]) > 250000.0) whole[c] = 0.0;
                }
                motion.valid = true;
            }
            now = chart;
            seen = true;
            return motion;
        }
    };
}
