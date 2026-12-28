//
// RT64
//

#pragma once

#include <array>
#include <future>
#include <memory>

#include "common/rt64_wr64_ripple_spectrum.h"

#include "rt64_render_worker.h"

namespace RT64 {
    // GPU copies of the ripple spectrum, refreshed once per presented frame.
    // The transform runs beside the renderer, so the maps show the previous
    // frame's time: a constant delay nobody can see.
    // The renderer's completion fence keeps the upload buffer from being in use.
    class Wr64RippleMaps {
        Wr64RippleSpectrum spectrum;
        std::array<std::unique_ptr<RenderTexture>, Wr64RippleSpectrum::Cascades> textures;
        std::unique_ptr<RenderBuffer> upload;
        std::array<uint32_t, Wr64RippleSpectrum::Mips> offsets{};
        uint32_t cascadeBytes = 0;
        float seconds = -1.0f;
        bool pending = false;
        std::future<void> job; // Owns the spectrum while valid. Destroyed, and so awaited, first.

    public:
        bool update(RenderWorker *worker, float newSeconds);
        void record(RenderWorker *worker);
        const RenderTexture *texture(uint32_t cascade) const { return textures[cascade].get(); }
    };
}
