#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace RT64 {
    // Visual continuation of the native waves beyond their small hexagon.
    //
    // The game advances its spring lattice only 10 to 16 cells around the
    // camera and draws flat water behind it, although its wave generators keep
    // writing into the whole world grid. This runs the same lattice over a
    // larger hexagon in renderer-owned memory. Native cells always win near the
    // camera, so game memory, handling and buoys are never changed.
    //
    // Every cell has a fixed world position. Interpolated frames therefore only
    // need the height difference of a cell between two game frames.
    inline constexpr uint32_t wr64WaveRangeMode(uint32_t mode) { return mode <= 2U ? mode : 0U; }
    inline constexpr int32_t wr64WaveRangeRings(uint32_t mode) {
        return mode == 2U ? 48 : mode == 1U ? 26 : 0;
    }
    inline std::atomic<uint32_t> wr64WaveRangeSetting{0U};
    inline void setWr64WaveRangeMode(uint32_t mode) {
        wr64WaveRangeSetting.store(wr64WaveRangeMode(mode), std::memory_order_relaxed);
    }
    inline uint32_t getWr64WaveRangeMode() {
        return wr64WaveRangeSetting.load(std::memory_order_relaxed);
    }

    // Set while a course has a sea of its own. Its waves are as high far away as
    // they should be, and have to be seen in time.
    inline std::atomic<bool> wr64OceanWavesAuthored{false};

    inline int32_t wr64OceanRing(int32_t q, int32_t r) {
        return std::max({std::abs(q), std::abs(r), std::abs(q - r)});
    }

    // One immutable frame of the continued surface, relative to its center cell.
    struct Wr64OceanField {
        static constexpr int32_t Columns = 128, Rows = 384;
        uint64_t serial = 0; // Changes whenever the history is discarded.
        int32_t extent = 0, nativeRings = 0;
        int32_t column = 0, row = 0;
        std::vector<float> height; // World units above the tide.

        size_t index(int32_t q, int32_t r) const {
            return size_t(r + extent) * size_t(2 * extent + 1) + size_t(q + extent);
        }
        bool contains(int32_t q, int32_t r) const { return wr64OceanRing(q, r) <= extent; }
        float at(int32_t q, int32_t r) const { return contains(q, r) ? height[index(q, r)] : 0.0f; }

        static float x(int32_t q, int32_t r) { return float(64 * q - 32 * r); }
        static float z(int32_t r) {
            return float(std::trunc(55.42562584 * double(r) + (r < 0 ? -0.5 : 0.5)));
        }
        // The native environment-map coordinates (func_80050204) without their
        // intermediate integer truncation.
        std::array<float, 2> texcoord(int32_t q, int32_t r) const {
            const float up = at(q - 1, r - 1), down = at(q, r + 1), right = at(q + 1, r);
            const float a = (up + down - 2.0f * right) * 64.0f, b = (up - down) * 110.0f;
            const float scale = 15.5f / std::sqrt(a * a + b * b + 12582912.0f);
            return {16.0f + a * scale, 16.0f + b * scale};
        }
        static size_t cell(int32_t column, int32_t row) {
            const int32_t low = column & (Columns - 1);
            return size_t(((row + (column - low)) % Rows + Rows) % Rows) * size_t(Columns) + size_t(low);
        }
        // Shortest step between two center cells on the wrapped world grid.
        static std::array<int32_t, 2> step(int32_t column0, int32_t row0, int32_t column1, int32_t row1) {
            std::array<int32_t, 2> best{INT32_MAX / 4, INT32_MAX / 4};
            for (int32_t a = -3; a <= 3; ++a) for (int32_t b = -2; b <= 2; ++b) {
                const int32_t q = column1 - column0 + a * Columns, r = row1 - row0 - a * Columns + b * Rows;
                if (wr64OceanRing(q, r) < wr64OceanRing(best[0], best[1])) best = {q, r};
            }
            return best;
        }
    };

    class Wr64OceanSimulation {
        static constexpr size_t Cells = size_t(Wr64OceanField::Columns) * Wr64OceanField::Rows;
        static constexpr int32_t BlendRings = 5, SpongeRings = 6;
        std::vector<float> height, velocity, force;
        std::vector<int16_t> seen;     // Native heights after the previous step.
        std::vector<uint8_t> source;   // Recently written by a native generator.
        std::array<uint32_t, 6> scene{};
        std::shared_ptr<const Wr64OceanField> last;
        uint64_t serial = 0;
        float calm = 0.0f;             // Eased height limit of distant waves.

    public:
        // ram: RDRAM with 32-bit words in host order, after the native step.
        // centerKey: the native byte offset of the center cell.
        std::shared_ptr<const Wr64OceanField> advance(const uint8_t *ram, uint32_t centerKey,
            int32_t nativeRings, int32_t extent, const std::array<uint32_t, 6> &currentScene) {
            if (extent <= nativeRings + 2 || nativeRings <= BlendRings || centerKey >= Cells * 4U || (centerKey & 3U)) {
                last.reset();
                return {};
            }
            const auto word = [&](uint32_t address) {
                int32_t value; std::memcpy(&value, ram + (address & 0x7FFFFFU), 4); return value;
            };
            const auto nativeHeight = [&](size_t cell) {
                int16_t value; std::memcpy(&value, ram + ((0x162420U + cell * 4U) ^ 2U), 2); return value;
            };
            const auto nativeVelocity = [&](size_t cell) {
                int16_t value; std::memcpy(&value, ram + ((0x162422U + cell * 4U) ^ 2U), 2); return value;
            };
            // Native spring constants: v += (neighbour - own) >> spring
            // - (neighbour + own) >> restore for six neighbours; v -= v >> damping.
            const int32_t restoreShift = word(0x800D4724U), springShift = word(0x800D472CU), dampingShift = word(0x800D4730U);
            if (restoreShift < 1 || restoreShift > 30 || springShift < 1 || springShift > 30 || dampingShift < 1 || dampingShift > 30) {
                last.reset();
                return {};
            }
            const float spring = std::ldexp(1.0f, -springShift), restore = std::ldexp(1.0f, -restoreShift);
            const float damping = 1.0f - std::ldexp(1.0f, -dampingShift);
            // The highest lattice mode must stay inside the stable range.
            if (9.0f * spring + 12.0f * restore > 3.8f) { last.reset(); return {}; }

            const int32_t column = int32_t((centerKey / 4U) % Wr64OceanField::Columns);
            const int32_t row = int32_t((centerKey / 4U) / Wr64OceanField::Columns);
            bool restart = !last || last->extent != extent || last->nativeRings != nativeRings || currentScene != scene || seen.size() != Cells;
            if (!restart) {
                const auto moved = Wr64OceanField::step(last->column, last->row, column, row);
                restart = wr64OceanRing(moved[0], moved[1]) > 6;
            }
            const auto forEach = [&](int32_t rings, auto &&visit) {
                for (int32_t r = -rings; r <= rings; ++r)
                    for (int32_t q = std::max(-rings, r - rings); q <= std::min(rings, r + rings); ++q)
                        visit(q, r, Wr64OceanField::cell(column + q, row + r));
            };
            if (restart) {
                ++serial;
                height.assign(Cells, 0.0f); velocity.assign(Cells, 0.0f); force.assign(Cells, 0.0f);
                source.assign(Cells, 0); seen.resize(Cells);
                scene = currentScene;
            }
            else {
                // A paused game keeps drawing the same native step.
                bool changed = last->column != column || last->row != row;
                if (!changed) forEach(nativeRings - 1, [&](int32_t, int32_t, size_t cell) {
                    changed = changed || nativeHeight(cell) != seen[cell];
                });
                if (!changed) return last;

                // Outside the native hexagon only wave generators write heights.
                forEach(extent, [&](int32_t q, int32_t r, size_t cell) {
                    if (wr64OceanRing(q, r) <= nativeRings) { source[cell] = 0; return; }
                    if (nativeHeight(cell) != seen[cell]) source[cell] = 3;
                    else if (source[cell]) --source[cell];
                    if (source[cell]) { height[cell] = float(nativeHeight(cell)) / 256.0f; velocity[cell] = 0.0f; }
                });
                forEach(extent, [&](int32_t q, int32_t r, size_t cell) {
                    static constexpr int32_t neighbours[6][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}};
                    if (source[cell]) { force[cell] = 0.0f; return; } // Known, not to be worked out.
                    float sum = 0.0f;
                    for (const auto &n : neighbours) if (wr64OceanRing(q + n[0], r + n[1]) <= extent) {
                        const float other = height[Wr64OceanField::cell(column + q + n[0], row + r + n[1])];
                        sum += (other - height[cell]) * spring - (other + height[cell]) * restore;
                    }
                    force[cell] = sum;
                });
                forEach(extent, [&](int32_t q, int32_t r, size_t cell) {
                    if (source[cell] && extent - wr64OceanRing(q, r) >= SpongeRings) return;
                    velocity[cell] += force[cell];
                    height[cell] = std::clamp(height[cell] + velocity[cell], -127.0f, 127.0f);
                    velocity[cell] *= damping;
                    // Absorb waves at the outer edge instead of reflecting them.
                    const int32_t inside = extent - wr64OceanRing(q, r);
                    if (inside < SpongeRings) {
                        const float keep = 0.8f + 0.2f * float(inside) / float(SpongeRings);
                        height[cell] *= keep; velocity[cell] *= keep;
                    }
                });
            }
            // Follow the native cells: exactly near the camera, loosely toward
            // the native rim, whose cells lack neighbours and start out stale.
            forEach(nativeRings - 1, [&](int32_t q, int32_t r, size_t cell) {
                const int32_t inside = nativeRings - wr64OceanRing(q, r);
                const float t = std::min(float(inside) / float(BlendRings), 1.0f);
                const float weight = (restart || inside >= BlendRings) ? 1.0f : 0.5f * t * t;
                height[cell] += (float(nativeHeight(cell)) / 256.0f - height[cell]) * weight;
                velocity[cell] += (float(nativeVelocity(cell)) / 256.0f - velocity[cell]) * weight;
            });
            for (size_t cell = 0; cell < Cells; ++cell) seen[cell] = nativeHeight(cell);

            // Generators far away lack the damping of neighbouring native water
            // and would stand up like a wall at the horizon. Distant waves are
            // never drawn higher than the sea the player is riding on.
            float peak = 0.0f;
            forEach(nativeRings - BlendRings, [&](int32_t, int32_t, size_t cell) {
                peak = std::max(peak, std::fabs(height[cell]));
            });
            peak = std::clamp(peak, 6.0f, 40.0f);
            calm = restart ? peak : calm + (peak - calm) * 0.03f;

            auto field = std::make_shared<Wr64OceanField>();
            field->serial = serial; field->extent = extent; field->nativeRings = nativeRings;
            field->column = column; field->row = row;
            field->height.assign(size_t(2 * extent + 1) * size_t(2 * extent + 1), 0.0f);
            // High waves have to be seen in time, so the surface flattens late.
            const float fadeStart = std::max(float(nativeRings + extent) * 0.5f, float(extent) - 9.0f);
            forEach(extent, [&](int32_t q, int32_t r, size_t cell) {
                const float t = std::clamp((float(wr64OceanRing(q, r)) - fadeStart) / (float(extent) - fadeStart), 0.0f, 1.0f);
                float value = height[cell];
                const float limited = wr64OceanWavesAuthored.load(std::memory_order_relaxed) ? value : calm * std::tanh(value / calm);
                value += (limited - value) * std::clamp(float(wr64OceanRing(q, r) - (nativeRings - BlendRings)) / float(BlendRings + 3), 0.0f, 1.0f);
                field->height[field->index(q, r)] = value * (1.0f - t * t * (3.0f - 2.0f * t));
            });
            last = field;
            return last;
        }
    };

    // Presentation record of one continued sheet, kept with its workload.
    struct Wr64OceanDraw {
        struct Cell { uint32_t vertex; int32_t q, r; };
        std::shared_ptr<const Wr64OceanField> field;
        double tide = 0.0;
        std::vector<Cell> cells;
        std::vector<uint32_t> outer;
    };
}
