#pragma once

#include <memory>

#include "common/rt64_plume.h"

namespace RT64 {
    // Draws the water surface into a depth texture of its own. The water shaders
    // compare with it, so that a wave does not show through the one before it.
    // It uses the vertex and geometry shaders shared by all enhanced water.
    class Wr64WaterDepthPipelineCache;
    class Wr64WaterDepthPipeline {
        std::unique_ptr<Wr64WaterDepthPipelineCache> cache_;
    public:
        Wr64WaterDepthPipeline();
        ~Wr64WaterDepthPipeline();
        // Null until the pipeline has been built in the background.
        const RenderPipeline *get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples);
        void waitForPending();
        void reset(); // Caller must ensure GPU/layout users are idle.
    };
}
