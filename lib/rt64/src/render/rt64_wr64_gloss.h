#pragma once

#include <memory>

#include "common/rt64_plume.h"

namespace RT64 {
    // Draws the wet film of Wr64GlossPS.hlsl over a draw of the game.
    class Wr64GlossPipelineCache;
    class Wr64GlossPipeline {
        std::unique_ptr<Wr64GlossPipelineCache> cache_;
    public:
        Wr64GlossPipeline();
        ~Wr64GlossPipeline();
        // Null until its background build has finished.
        const RenderPipeline *get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples, RenderFormat color);
        void waitForPending();
        void reset();
    };
}
