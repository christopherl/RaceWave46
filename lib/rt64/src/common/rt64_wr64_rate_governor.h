#pragma once

#include <algorithm>
#include <cstdint>

namespace RT64 {
// Every native step has to render all of its interpolated frames before the
// next step is due. A rate the GPU cannot sustain therefore does not merely
// lose frames: it backs up into the game itself and arrives as long freezes.
// This picks the highest rate that fits, up to the requested one. Reduced rates
// are whole multiples of the native rate, so that every step gets the same
// number of evenly spaced frames, which is also what variable refresh needs.
class Wr64RateGovernor {
public:
    static constexpr uint32_t MinimumRate = 60;
    static constexpr double DropLoad = 0.97;
    static constexpr double SettleLoad = 0.92;
    static constexpr double RaiseLoad = 0.80;
    static constexpr uint32_t DropSteps = 4;
    static constexpr uint32_t RaiseSteps = 100;
    static constexpr uint32_t RaiseStepsMax = 1600;
    static constexpr uint32_t RaiseTrialSteps = 400;

    uint32_t rate(uint32_t requested) {
        if (requested != requestedRate) {
            requestedRate = currentRate = requested;
            primed = false;
            behindMs = 0.0;
            overSteps = underSteps = trialSteps = 0;
            raiseSteps = RaiseSteps;
        }
        return currentRate;
    }

    // Whether the remaining interpolated frames of this step should be left out.
    // Counts only actual work, never the deliberate waits for the presenter, and
    // tolerates being behind by one output frame, which the queue absorbs. That
    // keeps ordinary scheduling jitter from dropping frames.
    bool skipRemaining(double workMs, double nextFrameMs, uint32_t nativeRate) const {
        if ((nativeRate == 0) || (currentRate <= nativeRate)) {
            return false;
        }
        return (behindMs + workMs + nextFrameMs) > (1000.0 / nativeRate + 1000.0 / currentRate);
    }

    // Reports one finished native step: the time spent rendering its frames and
    // the time spent preparing them, both without any deliberate waiting.
    void step(double renderMs, uint32_t frames, double setupMs, uint32_t nativeRate) {
        if ((frames == 0) || (nativeRate == 0) || (currentRate <= nativeRate)) {
            overSteps = underSteps = 0;
            behindMs = 0.0;
            return;
        }

        // The cap keeps a single stall from shortening many steps after it.
        behindMs = std::clamp(behindMs + renderMs + setupMs - 1000.0 / nativeRate, 0.0, 1000.0 / currentRate);

        const double sample = renderMs / frames;
        frameMs = primed ? (frameMs + (sample - frameMs) * 0.25) : sample;
        overheadMs = primed ? (overheadMs + (setupMs - overheadMs) * 0.25) : setupMs;
        primed = true;
        if (trialSteps > 0) {
            trialSteps--;
        }

        if (load(currentRate, nativeRate) > DropLoad) {
            underSteps = 0;
            if (++overSteps >= DropSteps) {
                overSteps = 0;
                drop(nativeRate);
            }
            return;
        }

        overSteps = 0;
        const uint32_t higher = std::min((currentRate / nativeRate + 1) * nativeRate, requestedRate);
        if ((higher > currentRate) && (load(higher, nativeRate) < RaiseLoad)) {
            if (++underSteps >= raiseSteps) {
                underSteps = 0;
                trialSteps = RaiseTrialSteps;
                currentRate = higher;
            }
        }
        else {
            underSteps = 0;
        }
    }

private:
    uint32_t requestedRate = 0;
    uint32_t currentRate = 0;
    uint32_t overSteps = 0;
    uint32_t underSteps = 0;
    uint32_t trialSteps = 0;
    uint32_t raiseSteps = RaiseSteps;
    bool primed = false;
    double frameMs = 0.0;
    double overheadMs = 0.0;
    double behindMs = 0.0;

    double load(uint32_t rate, uint32_t nativeRate) const {
        return (overheadMs * nativeRate + frameMs * rate) / 1000.0;
    }

    void drop(uint32_t nativeRate) {
        if (currentRate <= MinimumRate) {
            return;
        }

        const uint32_t lowest = ((MinimumRate + nativeRate - 1) / nativeRate) * nativeRate;
        uint32_t lower = ((currentRate - 1) / nativeRate) * nativeRate;
        while ((lower > lowest) && (load(lower, nativeRate) > SettleLoad)) {
            lower -= nativeRate;
        }

        if (lower < lowest) {
            return;
        }

        // A raise that did not hold is retried ever more rarely, so a
        // borderline scene settles instead of switching back and forth.
        if (trialSteps > 0) {
            raiseSteps = std::min(raiseSteps * 2, RaiseStepsMax);
        }

        currentRate = lower;
    }
};
} // namespace RT64
