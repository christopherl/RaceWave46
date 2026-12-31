#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace RT64 {
    // An FFT ocean on the game's own wave grid: 384 rows of 128 cells, 64 units
    // apart in a triangular lattice, wrapping after about 8200 x 21300 units.
    // The game reads this grid both to draw the water and to float the boats,
    // so whatever is added here is seen and felt alike.
    class Wr64OceanSwell {
    public:
        static constexpr int Columns = 128, Rows = 384, Cells = Columns * Rows;
        struct Sea {
            double longest = 1900.0, shortest = 250.0; // Wavelengths, world units.
            double height = 13.0;                      // Root mean square.
            double wind = 0.9;                         // Direction, radians.
            double choppiness = 1.0;                   // 0 is round, 1 pointed crests.
            double gravity = 390.0;                    // Units per second squared.
            double focus = 1.0;                        // Above 1 the waves keep closer to the wind.
        };

    private:
        using Complex = std::complex<float>;
        static constexpr int N = 128;
        struct Mode { int32_t index, mirror; double speed; Complex ahead, back, x, z; };
        std::vector<Mode> modes_;
        std::array<Complex, N / 2> turn_{};
        std::array<uint8_t, N> reversed_{};
        std::vector<Complex> slant_;                   // exp(2 pi i n column / 384)
        std::array<std::vector<Complex>, 2> spectrum_; // [row * 128 + column] frequencies
        std::array<std::vector<Complex>, 3> part_;
        std::array<std::vector<Complex>, 2> field_;
        std::vector<float> height_;
        float choppiness_ = 0.0f;

        static Complex product(Complex a, Complex b) {
            return Complex(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real());
        }
        // 128 transforms side by side, each along one column.
        void transform(std::vector<Complex> &grid) const {
            for (int i = 0; i < N; ++i) if (reversed_[i] > i)
                std::swap_ranges(&grid[size_t(i) * N], &grid[size_t(i) * N] + N, &grid[size_t(reversed_[i]) * N]);
            for (int half = 1; half < N; half *= 2) for (int start = 0; start < N; start += half * 2) for (int j = 0; j < half; ++j) {
                const Complex w = turn_[size_t(j) * (N / 2 / half)];
                const float wr = w.real(), wi = w.imag();
                float *a = reinterpret_cast<float *>(&grid[size_t(start + j) * N]);
                float *b = reinterpret_cast<float *>(&grid[size_t(start + j + half) * N]);
                for (int c = 0; c < N * 2; c += 2) {
                    const float r = b[c] * wr - b[c + 1] * wi, i = b[c] * wi + b[c + 1] * wr;
                    b[c] = a[c] - r; b[c + 1] = a[c + 1] - i;
                    a[c] += r; a[c + 1] += i;
                }
            }
        }
        // Spectrum over (row frequency n, column frequency m) to cells. The
        // lattice wraps askew, which turns up as the extra phase in slant_.
        void synthesize(const std::vector<Complex> &from, std::vector<Complex> &to) {
            for (int r = 0; r < 3; ++r) {
                auto &grid = part_[r];
                for (int j = 0; j < N; ++j) for (int m = 0; m < N; ++m) grid[size_t(m) * N + j] = from[size_t(3 * j + r) * N + m];
                transform(grid);
                for (int c = 0; c < N; ++c) for (int j = 0; j < N; ++j)
                    grid[size_t(c) * N + j] = product(grid[size_t(c) * N + j], slant_[size_t(c) * Rows + 3 * j + r]);
                for (int y = 0; y < N; ++y) for (int x = y + 1; x < N; ++x) std::swap(grid[size_t(y) * N + x], grid[size_t(x) * N + y]);
                transform(grid);
            }
            constexpr double turn = 6.283185307179586;
            for (int row = 0; row < Rows; ++row) {
                const Complex w1(std::polar(1.0, turn * row / Rows)), w2(std::polar(1.0, turn * 2 * row / Rows));
                const Complex *a = &part_[0][size_t(row % N) * N], *b = &part_[1][size_t(row % N) * N], *c = &part_[2][size_t(row % N) * N];
                Complex *out = &to[size_t(row) * Columns];
                for (int x = 0; x < N; ++x) out[x] = a[x] + product(b[x], w1) + product(c[x], w2);
            }
        }

    public:
        static size_t cell(int column, int row) {
            const int low = column & (Columns - 1);
            return size_t((((row + column - low) % Rows) + Rows) % Rows) * Columns + size_t(low);
        }

        Wr64OceanSwell() : Wr64OceanSwell(Sea()) {}
        explicit Wr64OceanSwell(const Sea &sea) {
            constexpr double turn = 6.283185307179586;
            for (int i = 0; i < N / 2; ++i) turn_[i] = Complex(std::polar(1.0, turn * i / N));
            for (int i = 0; i < N; ++i) for (int b = 0; b < 7; ++b) if (i >> b & 1) reversed_[i] |= uint8_t(1 << (6 - b));
            slant_.resize(size_t(N) * Rows);
            for (int c = 0; c < N; ++c) for (int n = 0; n < Rows; ++n) slant_[size_t(c) * Rows + n] = Complex(std::polar(1.0, turn * double(c * n % Rows) / Rows));
            for (auto &s : spectrum_) s.resize(Cells);
            for (auto &p : part_) p.resize(size_t(N) * N);
            for (auto &f : field_) f.resize(Cells);
            height_.resize(Cells);
            choppiness_ = float(sea.choppiness);

            std::mt19937 random(1996);
            const auto uniform = [&] { return (double(random()) + 0.5) / 4294967296.0; };
            const auto gauss = [&] { const double r = std::sqrt(-2.0 * std::log(uniform())); return std::polar(r, turn * uniform()); };
            const double peak = turn / (sea.longest * 0.62);
            const auto amplitude = [&](double kx, double kz) {
                const double k = std::hypot(kx, kz);
                if (k < turn / sea.longest || k > turn / sea.shortest) return 0.0;
                const double along = (kx * std::cos(sea.wind) + kz * std::sin(sea.wind)) / k;
                const double spread = (along > 0.0 ? std::pow(along * along, sea.focus) + 0.05 / sea.focus : 0.02 / sea.focus);
                // Phillips: long swell carries the energy, short waves ride on it.
                return std::sqrt(std::exp(-peak * peak / (k * k)) * spread / (k * k * k * k));
            };
            double energy = 0.0;
            for (int n = 0; n < Rows / 2; ++n) for (int m = -N / 2 + 1; m < N / 2; ++m) {
                if (n == 0 && m <= 0) continue; // The conjugate half is implied.
                // Phase per column and per row, then per world unit.
                const double b = turn * n / Rows, a = turn * m / N + b;
                const double kx = a / 64.0, kz = (b + a * 0.5) / 55.42562584, k = std::hypot(kx, kz);
                const double forward = amplitude(kx, kz), backward = amplitude(-kx, -kz);
                if (forward == 0.0 && backward == 0.0) continue;
                Mode mode;
                mode.index = n * N + (m & (N - 1));
                mode.mirror = ((Rows - n) % Rows) * N + (-m & (N - 1));
                mode.speed = std::sqrt(sea.gravity * k);
                const auto ahead = gauss() * forward, back = gauss() * backward;
                mode.ahead = Complex(ahead); mode.back = Complex(back);
                mode.x = Complex(0.0f, float(kx / k)); mode.z = Complex(0.0f, float(kz / k));
                energy += 2.0 * (std::norm(ahead) + std::norm(back));
                modes_.push_back(mode);
            }
            const float scale = energy > 0.0 ? float(sea.height / std::sqrt(energy)) : 0.0f;
            for (auto &mode : modes_) { mode.ahead *= scale; mode.back *= scale; }
        }

        // Heights in world units for every cell, in the game's cell order.
        const std::vector<float> &update(double seconds) {
            constexpr double turn = 6.283185307179586;
            for (auto &s : spectrum_) std::fill(s.begin(), s.end(), Complex());
            for (const Mode &mode : modes_) {
                const Complex phase(std::polar(1.0, -std::fmod(mode.speed * seconds, turn)));
                const Complex h = product(mode.ahead, phase) + product(mode.back, std::conj(phase));
                const Complex dx = product(h, mode.x), dz = product(h, mode.z);
                // Height and x shift share one transform: h + i * dx.
                spectrum_[0][mode.index] = Complex(h.real() - dx.imag(), h.imag() + dx.real());
                spectrum_[0][mode.mirror] = Complex(h.real() + dx.imag(), -h.imag() + dx.real());
                spectrum_[1][mode.index] = dz;
                spectrum_[1][mode.mirror] = std::conj(dz);
            }
            synthesize(spectrum_[0], field_[0]);
            synthesize(spectrum_[1], field_[1]);
            // Water gathers under the crests. The grid cannot move sideways,
            // so fetch the height from where the water came from.
            for (int row = 0; row < Rows; ++row) for (int column = 0; column < Columns; ++column) {
                const size_t own = size_t(row) * Columns + column;
                const float x = -choppiness_ * field_[0][own].imag(), z = -choppiness_ * field_[1][own].real();
                const float down = z / 55.42562584f, across = x / 64.0f + down * 0.5f;
                const float c0 = std::floor(across), r0 = std::floor(down), u = across - c0, v = down - r0;
                const int c = column + int(c0), r = row + int(r0);
                const float h00 = field_[0][cell(c, r)].real(), h11 = field_[0][cell(c + 1, r + 1)].real();
                height_[own] = u > v
                    ? h00 * (1.0f - u) + field_[0][cell(c + 1, r)].real() * (u - v) + h11 * v
                    : h00 * (1.0f - v) + field_[0][cell(c, r + 1)].real() * (v - u) + h11 * u;
            }
            return height_;
        }

        // The game's own interpolation (func_8004D30C), before its rounding.
        static std::array<float, 2> position(int column, int row) {
            return { 64.0f * float(column) - 32.0f * float(row), 55.42562584f * float(row) };
        }
        size_t modes() const { return modes_.size(); }
    };
}
