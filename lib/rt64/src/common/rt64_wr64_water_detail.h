#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace RT64 {
    // Must match WR64_WATER_DETAIL_PERIOD in Wr64WaterDetail.hlsli.
    inline constexpr float Wr64WaterDetailPeriod = 64.0f;

    // Ripples have no counterpart in the game state, so they need a clock of
    // their own. It runs with the native water and stands still with it, for
    // instance while the race is paused.
    class Wr64WaterDetailClock {
        uint64_t previousWaves_ = 0;
        double previousSeconds_ = 0.0, clock_ = 0.0;
        bool started_ = false;
    public:
        struct Step { float seconds = 0.0f, delta = 0.0f; };

        // Samples the native wave heights (0x30000 bytes at 80162420). The
        // game rewrites them on every simulated step and never while paused.
        static uint64_t waves(const uint8_t *ram, size_t size) {
            constexpr size_t first = 0x162420, bytes = 0x30000, stride = 60;
            if (!ram || size < first + bytes) return 0;
            uint64_t hash = 1469598103934665603ULL;
            for (size_t i = 0; i + 4 <= bytes; i += stride) {
                uint32_t value;
                std::memcpy(&value, ram + first + i, sizeof(value));
                hash = (hash ^ value) * 1099511628211ULL;
            }
            return hash;
        }

        // Called once per native frame, in order.
        Step advance(uint64_t waves, bool raceRunning, double nowSeconds) {
            const bool moving = started_ && (raceRunning || waves != previousWaves_);
            // A loading pause must not turn into one long jump.
            const double delta = moving && std::isfinite(nowSeconds)
                ? std::clamp(nowSeconds - previousSeconds_, 0.0, 0.1) : 0.0;
            started_ = true;
            previousWaves_ = waves;
            previousSeconds_ = nowSeconds;
            clock_ = std::fmod(clock_ + delta, double(Wr64WaterDetailPeriod));
            // Just below the period, rounding to float can land on it.
            const float seconds = float(clock_);
            return { seconds < Wr64WaterDetailPeriod ? seconds : 0.0f, float(delta) };
        }
    };

    // Strength of the wind ripples and of the surf along the shore. Drake Lake
    // lies in still morning mist and should mirror its surroundings.
    inline std::array<float, 2> wr64WaterWind(uint32_t course) {
        constexpr uint32_t DrakeLake = 4;
        return course == DrakeLake ? std::array<float, 2>{ 0.22f, 0.45f } : std::array<float, 2>{ 1.0f, 1.0f };
    }

    // Extra presentations between two native frames look back along the step.
    inline float wr64WaterDetailSeconds(float seconds, float delta, float curFrameWeight) {
        const float weight = std::isfinite(curFrameWeight) ? std::clamp(curFrameWeight, 0.0f, 1.0f) : 1.0f;
        const float value = seconds - delta * (1.0f - weight);
        return value < 0.0f ? value + Wr64WaterDetailPeriod : value;
    }

    // Wave Roundness has two implementations. The curved surface needs the
    // Direct3D 12 water shaders. The older height filter works everywhere and
    // also covers menus. The renderer reports here whether every water draw of
    // its last frame could use the curved surface; until then, and whenever
    // that stops being true, the filter stays in charge.
    inline std::atomic_bool wr64WaterCurveReady{false};

    struct Wr64WaterRoundness {
        float curve = 0.0f;  // Zero keeps flat triangles, one is fully curved.
        float filter = 0.0f; // Height filter strength.
    };

    // Up to the recommended 50% the surface only becomes rounder and wave
    // heights stay native. Beyond that the filter also calms the waves.
    inline Wr64WaterRoundness wr64WaterRoundness(float strength, bool curveActive) {
        if (!std::isfinite(strength)) strength = 0.0f;
        strength = std::clamp(strength, 0.0f, 1.0f);
        if (!curveActive) return { 0.0f, strength };
        return { std::min(strength * 2.0f, 1.0f), std::max(strength - 0.5f, 0.0f) };
    }

    // How the final clip position reacts to world height, and the clip z of the
    // camera position. Matrix is column major, applied to column vectors.
    struct Wr64WaterClip {
        float up[4] = {};
        float cameraZ = 0.0f;
        bool valid = false;
    };

    inline Wr64WaterClip wr64WaterClip(const float matrix[16], const std::array<float, 3> &camera,
        const std::array<float, 3> &scale, const std::array<float, 3> &translate,
        const std::array<float, 2> &resolution) {
        Wr64WaterClip result;
        if (!(resolution[0] > 0.0f) || !(resolution[1] > 0.0f)) return result;
        const float halfWidth = resolution[0] * 0.5f, halfHeight = resolution[1] * 0.5f;
        const float *up = matrix + 4;
        result.up[0] = (up[0] * scale[0] + up[3] * translate[0]) / halfWidth - up[3];
        result.up[1] = (up[1] * scale[1] - up[3] * translate[1]) / halfHeight + up[3];
        result.up[2] = up[2] * scale[2] + up[3] * translate[2];
        result.up[3] = up[3];
        float z = matrix[14], w = matrix[15];
        for (int i = 0; i < 3; ++i) {
            z += matrix[i * 4 + 2] * camera[i];
            w += matrix[i * 4 + 3] * camera[i];
        }
        result.cameraZ = z * scale[2] + w * translate[2];
        result.valid = std::isfinite(result.cameraZ) && std::all_of(result.up, result.up + 4,
            [](float value) { return std::isfinite(value); });
        return result;
    }
}
