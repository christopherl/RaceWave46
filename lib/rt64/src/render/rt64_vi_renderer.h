//
// RT64
//

#pragma once

#include "common/rt64_user_configuration.h"
#include "common/rt64_wr64_present_region.h"
#include "hle/rt64_vi.h"

#include "rt64_descriptor_sets.h"
#include "rt64_shader_library.h"

#include "common/rt64_wr64_picture_look.h"
#include "rt64_wr64_glow.h"

namespace RT64 {
    struct VIRenderer {
        std::unique_ptr<VideoInterfaceDescriptorSet> descriptorSet;
        const RenderSampler *descriptorSetSampler = nullptr;
        Wr64Glow glow;
        const RenderTexture *glowTexture = nullptr;
        Wr64LookFade lookFade;
        float lookLevel = 0.0f;

        struct RenderParams {
            RenderDevice *device = nullptr;
            RenderCommandList *commandList = nullptr;
            RenderTexture *texture = nullptr;
            const RenderSwapChain *swapChain = nullptr;
            const ShaderLibrary *shaderLibrary = nullptr;
            RenderFormat textureFormat = RenderFormat::UNKNOWN;
            // The render target may round its width for allocation/alignment. Keep
            // that scale for texture sampling, but use the unrounded scale below
            // when placing the final VI image in the host window.
            hlslpp::float2 resolutionScale;
            hlslpp::float2 presentationResolutionScale;
            uint32_t downsamplingScale = 0;
            uint32_t textureWidth = 0;
            uint32_t textureHeight = 0;
            UserConfiguration::Filtering filtering = UserConfiguration::Filtering::Linear;
            // Replace the configured scaling filter for the final image.
            bool wr64Fxaa = false;
            bool wr64BootLogo = false;
            const VI *vi = nullptr;
            bool removeBlackBorders = false;
            Wr64PresentRegion outputRegion;
        };

        VIRenderer();
        ~VIRenderer();
        // Draws the glow; call before the output's framebuffer is set. Without it
        // render shows neither glow nor course colors.
        void prepareLook(const RenderParams &p);
        void render(const RenderParams &p);
        static void getViewportAndScissor(const RenderSwapChain *swapChain, const VI &vi, hlslpp::float2 resolutionScale, uint32_t downsamplingScale, bool removeBlackBorders, RenderViewport &viewport, RenderRect &scissor);
    };
};
