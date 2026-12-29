//
// RT64
//

#include "rt64_wr64_glow.h"

#include <algorithm>

#ifdef _WIN32
#include "plume_d3d12.h"
#include "shaders/FullScreenVS.hlsl.dxil.h"
#include "shaders/Wr64GlowPS.hlsl.dxil.h"
#endif

namespace RT64 {
    struct GlowCB {
        float texel[2], limit[2], gamma;
        uint32_t step;
    };

    bool Wr64Glow::build(RenderDevice *device) {
#ifdef _WIN32
        if (failed || pipeline) return !failed;
        failed = true;
        RenderSamplerDesc samplerDesc;
        samplerDesc.minFilter = RenderFilter::LINEAR;
        samplerDesc.magFilter = RenderFilter::LINEAR;
        samplerDesc.addressU = RenderTextureAddressMode::CLAMP;
        samplerDesc.addressV = RenderTextureAddressMode::CLAMP;
        samplerDesc.addressW = RenderTextureAddressMode::CLAMP;
        sampler = device->createSampler(samplerDesc);
        vertex = device->createShader(FullScreenVSBlobDXIL, sizeof(FullScreenVSBlobDXIL), "VSMain", RenderShaderFormat::DXIL);
        pixel = device->createShader(Wr64GlowPSBlobDXIL, sizeof(Wr64GlowPSBlobDXIL), "PSMain", RenderShaderFormat::DXIL);
        if (!sampler || !vertex || !pixel) return false;
        VideoInterfaceDescriptorSet setDesc(sampler.get());
        RenderPipelineLayoutBuilder builder;
        builder.begin();
        builder.addPushConstant(0, 0, sizeof(GlowCB), RenderShaderStageFlag::PIXEL);
        builder.addDescriptorSet(setDesc);
        builder.end();
        layout = builder.create(device);
        if (!layout) return false;
        RenderGraphicsPipelineDesc desc;
        desc.pipelineLayout = layout.get();
        desc.vertexShader = vertex.get();
        desc.pixelShader = pixel.get();
        desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
        desc.renderTargetFormat[0] = RenderFormat::R16G16B16A16_FLOAT;
        desc.renderTargetCount = 1;
        desc.cullMode = RenderCullMode::NONE;
        desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
        pipeline = device->createGraphicsPipeline(desc);
        failed = !pipeline || static_cast<D3D12GraphicsPipeline *>(pipeline.get())->d3d == nullptr;
        return !failed;
#else
        return false;
#endif
    }

    const RenderTexture *Wr64Glow::draw(RenderDevice *device, RenderCommandList *list, const RenderTexture *input,
        float inputWidth, float inputHeight, float pictureWidth, float pictureHeight, float gamma) {
        if (!build(device) || input == nullptr || inputWidth < 1.0f || inputHeight < 1.0f) return nullptr;
        const uint32_t width = std::max(uint32_t(pictureWidth / 4.0f), 16u), height = std::max(uint32_t(pictureHeight / 4.0f), 16u);
        for (size_t i = 0; i < levels.size(); ++i) {
            Level &level = levels[i];
            const uint32_t w = i == 0 ? width : std::max(width / 4, 4u), h = i == 0 ? height : std::max(height / 4, 4u);
            if (level.texture && level.width == w && level.height == h) continue;
            level.target.reset();
            level.texture = device->createTexture(RenderTextureDesc::ColorTarget(w, h, RenderFormat::R16G16B16A16_FLOAT));
            if (!level.texture) { failed = true; return nullptr; }
            const RenderTexture *color = level.texture.get();
            level.target = device->createFramebuffer(RenderFramebufferDesc(&color, 1));
            if (!level.source) level.source = std::make_unique<VideoInterfaceDescriptorSet>(sampler.get(), device);
            level.width = w; level.height = h;
        }
        for (uint32_t i = 0; i < levels.size(); ++i) {
            Level &level = levels[i];
            const RenderTexture *source = i == 0 ? input : levels[i - 1].texture.get();
            level.source->setTexture(level.source->gInput, source, RenderTextureLayout::SHADER_READ);
            level.source->setTexture(level.source->gGlow, source, RenderTextureLayout::SHADER_READ);
            GlowCB constants;
            constants.texel[0] = 1.0f / (i == 0 ? inputWidth : float(levels[i - 1].width));
            constants.texel[1] = 1.0f / (i == 0 ? inputHeight : float(levels[i - 1].height));
            constants.limit[0] = i == 0 ? std::min(pictureWidth / inputWidth, 1.0f) : 1.0f;
            constants.limit[1] = i == 0 ? std::min(pictureHeight / inputHeight, 1.0f) : 1.0f;
            constants.gamma = gamma;
            constants.step = i;
            list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(level.texture.get(), RenderTextureLayout::COLOR_WRITE));
            list->setFramebuffer(level.target.get());
            list->setViewports(RenderViewport(0, 0, float(level.width), float(level.height)));
            list->setScissors(RenderRect(0, 0, level.width, level.height));
            list->setPipeline(pipeline.get());
            list->setGraphicsPipelineLayout(layout.get());
            list->setGraphicsDescriptorSet(level.source->get(), 0);
            list->setGraphicsPushConstants(0, &constants);
            list->setVertexBuffers(0, nullptr, 0, nullptr);
            list->drawInstanced(3, 1, 0, 0);
            list->setFramebuffer(nullptr);
            list->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(level.texture.get(), RenderTextureLayout::SHADER_READ));
        }
        return levels.back().texture.get();
    }
}
