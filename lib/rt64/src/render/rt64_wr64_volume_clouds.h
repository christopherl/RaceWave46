#pragma once

#include <array>
#include <future>
#include <memory>

#include "common/rt64_plume.h"
#include "common/rt64_wr64_volume_cloud_clock.h"

#include "rt64_render_worker.h"

namespace RT64 {
    // Clouds with depth for the storm, marched into pictures of the whole sky.
    // Both the sky and the water that mirrors it read them by direction.
    // The renderer's completion fence keeps everything here from being in use.
    class Wr64VolumeClouds {
        struct Program;
        std::array<std::unique_ptr<RenderTexture>, 3> pictures;
        std::array<std::unique_ptr<RenderFramebuffer>, 3> targets;
        std::unique_ptr<RenderTexture> noise;
        std::unique_ptr<RenderBuffer> upload;
        std::unique_ptr<Program> program;
        std::future<std::unique_ptr<Program>> job;
        bool failed = false, fresh = true;

    public:
        static constexpr uint32_t Width = 2048, Height = 512;
        Wr64VolumeCloudClock clock;

        Wr64VolumeClouds();
        ~Wr64VolumeClouds();
        // True once clouds can be drawn. The pipeline is built on the side.
        bool prepare(RenderWorker *worker, const RenderPipelineLayout *layout);
        // Uploads the noise once and readies the picture to draw into.
        void begin(RenderWorker *worker);
        // The caller has bound the descriptor sets of the renderer's layout.
        void draw(RenderWorker *worker);
        const RenderTexture *older() const { return pictures[clock.older].get(); }
        const RenderTexture *newer() const { return pictures[clock.newer].get(); }
        const RenderTexture *noiseTexture() const { return noise.get(); }
        void waitForPending();
        void reset(); // Before the pipeline layout goes away.
    };
}
