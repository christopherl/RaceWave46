#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <random>
#include <vector>

namespace RT64 {
    // Wind ripples for Water Detail: an animated wave spectrum in three sizes,
    // summed by FFT into tiling slope maps. The native waves, and everything
    // that floats on them, are not touched.
    //
    // Each texel holds the slope along x and z and the mean squared slope.
    // Averaged into mip levels, the difference between the two is the
    // roughness a pixel can no longer resolve.
    class Wr64RippleSpectrum {
    public:
        static constexpr int Size = 128, Bits = 7, Cascades = 3, Mips = Bits + 1;
        static constexpr double Period = 64.0; // Same as Wr64WaterDetailPeriod.
        struct Cascade { double patch, longest, shortest, rms, rotation; };
        // Patch sizes and rotations must match Wr64WaterRipples.hlsli. The
        // wavelength bands adjoin, so no wave is counted twice.
        static constexpr std::array<Cascade, Cascades> Layout{{
            { 610.0, 240.0, 27.0, 0.055, 0.0 },
            { 137.0, 27.0, 6.2, 0.075, 0.65 },
            { 31.0, 6.2, 1.4, 0.070, 1.32 } }};
        using Texel = std::array<int16_t, 4>;

    private:
        using Complex = std::complex<float>;
        struct Mode { uint16_t index, mirror; int16_t cycles; float kx, kz; Complex ahead, back; };
        std::array<std::vector<Mode>, Cascades> modes_;
        std::array<Complex, Size / 2> twiddle_{};
        std::array<uint8_t, Size> reversed_{};
        std::vector<Complex> phase_, grid_;
        std::array<std::vector<float>, 3> level_;
        std::array<std::array<std::vector<Texel>, Mips>, Cascades> texels_;

        // One pass over whole rows, so each butterfly runs over 128 columns.
        void columns() {
            for (int i = 0; i < Size; ++i) if (reversed_[i] > i)
                std::swap_ranges(&grid_[size_t(i) * Size], &grid_[size_t(i) * Size] + Size, &grid_[size_t(reversed_[i]) * Size]);
            for (int half = 1; half < Size; half *= 2) {
                for (int start = 0; start < Size; start += half * 2) for (int j = 0; j < half; ++j) {
                    const float wr = twiddle_[size_t(j) * (Size / 2 / half)].real(), wi = twiddle_[size_t(j) * (Size / 2 / half)].imag();
                    float *a = reinterpret_cast<float *>(&grid_[size_t(start + j) * Size]);
                    float *b = reinterpret_cast<float *>(&grid_[size_t(start + j + half) * Size]);
                    for (int c = 0; c < Size * 2; c += 2) {
                        const float r = b[c] * wr - b[c + 1] * wi, i = b[c] * wi + b[c + 1] * wr;
                        b[c] = a[c] - r; b[c + 1] = a[c + 1] - i;
                        a[c] += r; a[c + 1] += i;
                    }
                }
            }
        }
        void transpose() {
            for (int y = 0; y < Size; ++y) for (int x = y + 1; x < Size; ++x)
                std::swap(grid_[size_t(y) * Size + x], grid_[size_t(x) * Size + y]);
        }

    public:
        Wr64RippleSpectrum() {
            constexpr double turn = 6.283185307179586;
            for (int i = 0; i < Size / 2; ++i) twiddle_[i] = Complex(std::polar(1.0, turn * i / Size));
            for (int i = 0; i < Size; ++i) for (int b = 0; b < Bits; ++b) if (i >> b & 1) reversed_[i] |= uint8_t(1 << (Bits - 1 - b));
            grid_.resize(size_t(Size) * Size);
            for (auto &level : level_) level.resize(size_t(Size) * Size);
            std::mt19937 random(64);
            // The standard's normal distribution differs between libraries.
            const auto uniform = [&] { return (double(random()) + 0.5) / 4294967296.0; };
            const auto gauss = [&] { const double r = std::sqrt(-2.0 * std::log(uniform())); return std::polar(r, turn * uniform()); };
            int most = 0;
            for (int c = 0; c < Cascades; ++c) {
                const Cascade &layout = Layout[c];
                for (int m = 0; m < Mips; ++m) texels_[c][m].resize(size_t(Size >> m) * (Size >> m));
                const double wind = 0.6 - layout.rotation;
                double energy = 0.0;
                const auto amplitude = [&](int x, int z) {
                    const double kx = turn * x / layout.patch, kz = turn * z / layout.patch, k = std::hypot(kx, kz);
                    if (k < turn / layout.longest || k >= turn / layout.shortest) return 0.0;
                    // Slopes of equal strength at every scale; mostly downwind.
                    const double along = (kx * std::cos(wind) + kz * std::sin(wind)) / k;
                    const double spread = along > 0.0 ? 0.25 + 0.75 * along * along : 0.25 * (1.0 - along * along) + 0.04;
                    return std::sqrt(spread) / (k * k);
                };
                // Only one of k and -k is stored; the other is its conjugate.
                for (int z = 0; z < Size / 2; ++z) for (int x = -Size / 2 + 1; x < Size / 2; ++x) {
                    if (z == 0 && x <= 0) continue;
                    const double a = amplitude(x, z), b = amplitude(-x, -z);
                    if (a == 0.0 && b == 0.0) continue;
                    const double kx = turn * x / layout.patch, kz = turn * z / layout.patch, k = std::hypot(kx, kz);
                    Mode mode;
                    mode.index = uint16_t((z & (Size - 1)) * Size + (x & (Size - 1)));
                    mode.mirror = uint16_t((-z & (Size - 1)) * Size + (-x & (Size - 1)));
                    mode.kx = float(kx); mode.kz = float(kz);
                    // Whole cycles per period, so the clock can wrap.
                    mode.cycles = int16_t(std::max(1.0, std::round(std::sqrt(110.0 * k) * Period / turn)));
                    const auto ahead = gauss() * a, back = gauss() * b;
                    mode.ahead = Complex(ahead); mode.back = Complex(back);
                    energy += 2.0 * k * k * (std::norm(ahead) + std::norm(back));
                    most = std::max(most, int(mode.cycles));
                    modes_[c].push_back(mode);
                }
                const float scale = float(layout.rms / std::sqrt(energy));
                for (auto &mode : modes_[c]) { mode.ahead *= scale; mode.back *= scale; }
            }
            phase_.resize(size_t(most) + 1);
        }

        void update(double seconds) {
            constexpr double turn = 6.283185307179586;
            if (!std::isfinite(seconds)) seconds = 0.0;
            seconds -= std::floor(seconds / Period) * Period;
            for (size_t n = 0; n < phase_.size(); ++n) phase_[n] = Complex(std::polar(1.0, -turn * double(n) * seconds / Period));
            const auto product = [](Complex a, Complex b) {
                return Complex(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()); };
            for (int c = 0; c < Cascades; ++c) {
                std::fill(grid_.begin(), grid_.end(), Complex());
                for (const Mode &mode : modes_[c]) {
                    const Complex h = product(mode.ahead, phase_[mode.cycles]) + product(mode.back, std::conj(phase_[mode.cycles]));
                    // Two real fields in one transform: x slope + i * z slope.
                    grid_[mode.index] = product(h, Complex(-mode.kz, mode.kx));
                    grid_[mode.mirror] = product(std::conj(h), Complex(mode.kz, -mode.kx));
                }
                columns(); transpose(); columns(); transpose();
                for (size_t i = 0; i < grid_.size(); ++i) {
                    const float x = std::clamp(grid_[i].real(), -1.0f, 1.0f), z = std::clamp(grid_[i].imag(), -1.0f, 1.0f);
                    level_[0][i] = x; level_[1][i] = z; level_[2][i] = std::min((x * x + z * z) * 0.5f, 1.0f);
                }
                for (int m = 0; m < Mips; ++m) {
                    const int size = Size >> m;
                    if (m > 0) for (auto &field : level_) for (int z = 0; z < size; ++z) for (int x = 0; x < size; ++x) {
                        const float *from = &field[size_t(z) * size * 4 + size_t(x) * 2];
                        field[size_t(z) * size + x] = (from[0] + from[1] + from[size * 2] + from[size * 2 + 1]) * 0.25f;
                    }
                    for (size_t i = 0; i < texels_[c][m].size(); ++i) texels_[c][m][i] = {
                        int16_t(level_[0][i] * 32767.0f), int16_t(level_[1][i] * 32767.0f), int16_t(level_[2][i] * 32767.0f), 0 };
                }
            }
        }

        const std::vector<Texel> &texels(int cascade, int mip) const { return texels_[cascade][mip]; }
    };
}
