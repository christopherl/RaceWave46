#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../lib/rt64/src/common/rt64_wr64_lightning.h"

namespace wr64::audio {

// Thunder computed while it plays: noise, darker and longer the farther away
// the lightning was. Runs on the audio thread, so no locks and no allocation.
class Thunder {
public:
    // Adds the thunder of the latest strike to interleaved stereo samples.
    void mix(std::int16_t* output, std::size_t count, std::uint32_t rate, std::uint64_t now) {
        const RT64::Wr64Strike strike = RT64::wr64CurrentStrike();
        if (strike.start != 0 && strike.start != heard_) {
            heard_ = strike.start;
            // A strike older than its thunder belongs to an earlier moment.
            if (now < strike.start + 8000) begin(strike, now);
        }
        if (rate == 0) return;
        const float step = 1.0f / float(rate);
        for (Voice& voice : voices_) {
            if (!voice.active) continue;
            for (std::size_t i = 0; i + 1 < count; i += 2) {
                voice.time += step;
                if (voice.time < 0.0f) continue;
                if (voice.time > voice.length) { voice.active = false; break; }
                float left, right;
                sample(voice, step, left, right);
                output[i] = add(output[i], left);
                output[i + 1] = add(output[i + 1], right);
            }
        }
    }

private:
    struct Voice {
        bool active = false;
        float time = 0.0f, length = 0.0f, distance = 0.0f, pan = 0.0f;
        float roll = 0.0f, rollTarget = 1.0f, rollLeft = 0.0f;
        std::array<float, 2> low1{}, low2{}, crack1{}, crack2{}, block{};
        std::array<float, 4> claps{};
    };
    std::array<Voice, 3> voices_{};
    std::uint64_t heard_ = 0;
    std::uint32_t noise_ = 0x1F123BB5u;

    float white() {
        noise_ ^= noise_ << 13; noise_ ^= noise_ >> 17; noise_ ^= noise_ << 5;
        return float(std::int32_t(noise_)) / 2147483648.0f;
    }

    void begin(const RT64::Wr64Strike& strike, std::uint64_t now) {
        Voice* free = &voices_[0];
        for (Voice& voice : voices_) {
            if (!voice.active) { free = &voice; break; }
            if (voice.time > free->time) free = &voice;
        }
        *free = Voice();
        free->active = true;
        free->distance = strike.distance;
        free->time = float(double(now) - double(strike.start)) / 1000.0f - strike.thunderDelay();
        free->length = 4.5f + 4.0f * strike.distance;
        free->pan = strike.random(5) * 1.2f - 0.6f;
        float at = 0.0f;
        for (std::size_t i = 0; i < free->claps.size(); ++i) {
            free->claps[i] = at;
            at += 0.06f + 0.22f * strike.random(30 + std::uint32_t(i));
        }
    }

    void sample(Voice& v, float step, float& left, float& right) {
        // The rumble rolls: it swells and falls at irregular moments.
        if ((v.rollLeft -= step) <= 0.0f) {
            v.rollLeft = 0.10f + 0.28f * std::fabs(white());
            v.rollTarget = 0.25f + 0.75f * std::fabs(white());
        }
        v.roll += (v.rollTarget - v.roll) * std::min(step * 9.0f, 1.0f);
        const float t = v.time, near = 1.0f - v.distance;
        const float attack = std::min(t / (0.02f + 0.9f * v.distance), 1.0f);
        const float tail = std::min((v.length - t) / 1.2f, 1.0f);
        const float body = attack * tail * v.roll * std::exp(-t / (1.3f + 1.6f * v.distance));
        const float cutoff = 6.2831853f * step * ((120.0f + 260.0f * near) * std::exp(-t * 0.7f) + 75.0f);
        const float bright = std::min(6.2831853f * step * (700.0f + 3200.0f * std::exp(-t * 7.0f)), 0.9f);
        float clap = 0.0f;
        if (near > 0.35f && t < 1.6f) {
            for (std::size_t i = 0; i < v.claps.size(); ++i)
                if (t >= v.claps[i]) clap += std::exp(-(t - v.claps[i]) * 16.0f) / float(i + 1);
            clap *= (near - 0.35f) * 1.5f;
        }
        const float shared = white();
        std::array<float, 2> out;
        for (std::size_t c = 0; c < 2; ++c) {
            const float n = 0.6f * shared + 0.6f * white();
            v.low1[c] += (n - v.low1[c]) * cutoff;
            v.low2[c] += (v.low1[c] - v.low2[c]) * cutoff;
            v.block[c] += (v.low2[c] - v.block[c]) * (6.2831853f * step * 28.0f); // Keeps the inaudible depth out.
            float sum = (v.low2[c] - v.block[c]) * body * (10.0f + 5.0f * v.distance);
            if (clap > 0.0f) {
                v.crack1[c] += (n - v.crack1[c]) * bright;
                v.crack2[c] += (v.crack1[c] - v.crack2[c]) * (6.2831853f * step * 160.0f);
                sum += (v.crack1[c] - v.crack2[c]) * clap * 1.1f;
            }
            out[c] = std::tanh(sum * (1.0f - 0.35f * v.distance)) * 0.62f;
        }
        left = out[0] * std::min(1.0f - v.pan, 1.0f);
        right = out[1] * std::min(1.0f + v.pan, 1.0f);
    }

    static std::int16_t add(std::int16_t sample, float amount) {
        return std::int16_t(std::clamp(float(sample) + amount * 32767.0f, -32768.0f, 32767.0f));
    }
};
}
