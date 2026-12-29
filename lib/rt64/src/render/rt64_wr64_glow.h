#pragma once

#include <array>
#include <memory>

#include "common/rt64_plume.h"

#include "rt64_descriptor_sets.h"

namespace RT64 {
    // The glow around bright places of the final picture, small and blurred.
    class Wr64Glow {
        struct Level {
            std::unique_ptr<RenderTexture> texture;
            std::unique_ptr<RenderFramebuffer> target;
            std::unique_ptr<VideoInterfaceDescriptorSet> source;
            uint32_t width = 0, height = 0;
        };
        std::array<Level, 4> levels;
        std::unique_ptr<RenderShader> vertex, pixel;
        std::unique_ptr<RenderPipelineLayout> layout;
        std::unique_ptr<RenderPipeline> pipeline;
        std::unique_ptr<RenderSampler> sampler;
        bool failed = false;
        bool build(RenderDevice *device);
    public:
        // Records the passes; call outside of any framebuffer. The input must be
        // readable by shaders. Null when there is no glow to show.
        const RenderTexture *draw(RenderDevice *device, RenderCommandList *list, const RenderTexture *input,
            float inputWidth, float inputHeight, float pictureWidth, float pictureHeight, float gamma);
        // Compiles ahead of the first race.
        void prepare(RenderDevice *device) { build(device); }
    };
}
