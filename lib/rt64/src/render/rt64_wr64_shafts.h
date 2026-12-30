#pragma once

#include <memory>

#include "common/rt64_plume.h"

namespace RT64 {
    class Wr64ShaftPipelineCache;
    // Light shafts over the finished course; see Wr64ShaftsPS.hlsl.
    class Wr64ShaftPipeline {
        std::unique_ptr<Wr64ShaftPipelineCache> cache_;
    public:
        Wr64ShaftPipeline();
        ~Wr64ShaftPipeline();
        // Null until it is compiled, or where it cannot be drawn.
        const RenderPipeline *get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples, RenderFormat color);
        void waitForPending();
        void reset(); // GPU users and the old pipeline layout must be idle.
    };
}
