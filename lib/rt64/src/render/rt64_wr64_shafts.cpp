#include "rt64_wr64_shafts.h"

#include "common/rt64_wr64_async_cache.h"
#ifdef _WIN32
#include "plume_d3d12.h"
#include "shaders/FullScreenVS.hlsl.dxil.h"
#include "shaders/Wr64ShaftsPS.hlsl.dxil.h"
#include "shaders/Wr64ShaftsPSMS.hlsl.dxil.h"
#endif

namespace RT64 {
    class Wr64ShaftPipelineCache {
    public:
        struct Result {
            std::unique_ptr<RenderShader> vertex, pixel;
            std::unique_ptr<RenderPipeline> pipeline;
        };
        static constexpr size_t Capacity = 8; // One per sample count and color format.
        const void *device = nullptr, *layout = nullptr;
        Wr64AsyncCache<Result, Capacity> builds;
    };

    Wr64ShaftPipeline::Wr64ShaftPipeline() : cache_(std::make_unique<Wr64ShaftPipelineCache>()) { }
    Wr64ShaftPipeline::~Wr64ShaftPipeline() = default;
    void Wr64ShaftPipeline::waitForPending() { cache_->builds.waitForPending(); }
    void Wr64ShaftPipeline::reset() { cache_->builds.reset(); cache_->device = cache_->layout = nullptr; }

    const RenderPipeline *Wr64ShaftPipeline::get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples, RenderFormat color) {
        if (!device || !layout) return nullptr;
        if (!cache_->device) { cache_->device = device; cache_->layout = layout; }
        if (cache_->device != device || cache_->layout != layout) return nullptr;
        const size_t key = (samples.sampleCount >= 8 ? 3 : samples.sampleCount >= 4 ? 2 : samples.sampleCount >= 2 ? 1 : 0) +
            (color == RenderFormat::R8G8B8A8_UNORM ? 0 : 4);
        const auto *result = cache_->builds.get(key, [device, layout, samples, color]() -> std::unique_ptr<Wr64ShaftPipelineCache::Result> {
#ifdef _WIN32
            auto built = std::make_unique<Wr64ShaftPipelineCache::Result>();
            const bool several = samples.sampleCount > 1;
            built->vertex = device->createShader(FullScreenVSBlobDXIL, sizeof(FullScreenVSBlobDXIL), "VSMain", RenderShaderFormat::DXIL);
            built->pixel = several ? device->createShader(Wr64ShaftsPSMSBlobDXIL, sizeof(Wr64ShaftsPSMSBlobDXIL), "PSMain", RenderShaderFormat::DXIL) :
                device->createShader(Wr64ShaftsPSBlobDXIL, sizeof(Wr64ShaftsPSBlobDXIL), "PSMain", RenderShaderFormat::DXIL);
            if (!built->vertex || !built->pixel) return nullptr;
            RenderGraphicsPipelineDesc d;
            d.pipelineLayout = layout;
            d.vertexShader = built->vertex.get(); d.pixelShader = built->pixel.get();
            d.renderTargetCount = 1;
            d.renderTargetFormat[0] = color;
            // The light of the shafts over what they cover; the alpha of the
            // target holds coverage and stays as it is.
            auto &blend = d.renderTargetBlend[0];
            blend.blendEnabled = true;
            blend.srcBlend = RenderBlend::ONE; blend.dstBlend = RenderBlend::INV_SRC_ALPHA; blend.blendOp = RenderBlendOperation::ADD;
            blend.srcBlendAlpha = RenderBlend::ZERO; blend.dstBlendAlpha = RenderBlend::ONE; blend.blendOpAlpha = RenderBlendOperation::ADD;
            d.depthTargetFormat = RenderFormat::D32_FLOAT;
            d.depthEnabled = false; d.depthWriteEnabled = false;
            d.depthFunction = RenderComparisonFunction::ALWAYS;
            d.depthClipEnabled = false;
            d.cullMode = RenderCullMode::NONE;
            d.multisampling = samples;
            d.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
            built->pipeline = device->createGraphicsPipeline(d);
            if (!built->pipeline || !static_cast<D3D12GraphicsPipeline *>(built->pipeline.get())->d3d) return nullptr;
            return built;
#else
            return nullptr;
#endif
        }, false);
        return result ? result->pipeline.get() : nullptr;
    }
}
