#include "rt64_wr64_gloss.h"

#include "common/rt64_wr64_async_cache.h"
#ifdef _WIN32
#include "plume_d3d12.h"
#include "shaders/Wr64GlossVS.hlsl.dxil.h"
#include "shaders/Wr64GlossPS.hlsl.dxil.h"
#endif

namespace RT64 {
    class Wr64GlossPipelineCache {
    public:
        struct Result {
            std::unique_ptr<RenderShader> vertex, pixel;
            std::unique_ptr<RenderPipeline> pipeline;
        };
        static constexpr size_t Capacity = 8; // One per sample count and color format.
        const void *device = nullptr, *layout = nullptr;
        Wr64AsyncCache<Result, Capacity> builds;
    };

    Wr64GlossPipeline::Wr64GlossPipeline() : cache_(std::make_unique<Wr64GlossPipelineCache>()) { }
    Wr64GlossPipeline::~Wr64GlossPipeline() = default;
    void Wr64GlossPipeline::waitForPending() { cache_->builds.waitForPending(); }
    void Wr64GlossPipeline::reset() { cache_->builds.reset(); cache_->device = cache_->layout = nullptr; }

    const RenderPipeline *Wr64GlossPipeline::get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples, RenderFormat color) {
        if (!device || !layout) return nullptr;
        if (!cache_->device) { cache_->device = device; cache_->layout = layout; }
        if (cache_->device != device || cache_->layout != layout) return nullptr;
        const size_t key = (samples.sampleCount >= 8 ? 3 : samples.sampleCount >= 4 ? 2 : samples.sampleCount >= 2 ? 1 : 0) +
            (color == RenderFormat::R8G8B8A8_UNORM ? 0 : 4);
        const auto *result = cache_->builds.get(key, [device, layout, samples, color]() -> std::unique_ptr<Wr64GlossPipelineCache::Result> {
#ifdef _WIN32
            auto built = std::make_unique<Wr64GlossPipelineCache::Result>();
            built->vertex = device->createShader(Wr64GlossVSBlobDXIL, sizeof(Wr64GlossVSBlobDXIL), "VSMain", RenderShaderFormat::DXIL);
            built->pixel = device->createShader(Wr64GlossPSBlobDXIL, sizeof(Wr64GlossPSBlobDXIL), "PSMain", RenderShaderFormat::DXIL);
            if (!built->vertex || !built->pixel) return nullptr;
            static const RenderInputSlot slots[] = { RenderInputSlot(0, 16), RenderInputSlot(1, 8), RenderInputSlot(2, 16) };
            static const RenderInputElement elements[] = {
                RenderInputElement("POSITION", 0, 0, RenderFormat::R32G32B32A32_FLOAT, 0, 0),
                RenderInputElement("TEXCOORD", 0, 1, RenderFormat::R32G32_FLOAT, 1, 0),
                RenderInputElement("COLOR", 0, 2, RenderFormat::R32G32B32A32_FLOAT, 2, 0) };
            RenderGraphicsPipelineDesc d;
            d.pipelineLayout = layout;
            d.vertexShader = built->vertex.get(); d.pixelShader = built->pixel.get();
            d.inputSlots = slots; d.inputSlotsCount = uint32_t(std::size(slots));
            d.inputElements = elements; d.inputElementsCount = uint32_t(std::size(elements));
            d.renderTargetCount = 1;
            d.renderTargetFormat[0] = color;
            // The film's light plus what it leaves of the paint; the alpha of
            // the target holds coverage and stays as it is.
            auto &blend = d.renderTargetBlend[0];
            blend.blendEnabled = true;
            blend.srcBlend = RenderBlend::ONE; blend.dstBlend = RenderBlend::INV_SRC_ALPHA; blend.blendOp = RenderBlendOperation::ADD;
            blend.srcBlendAlpha = RenderBlend::ZERO; blend.dstBlendAlpha = RenderBlend::ONE; blend.blendOpAlpha = RenderBlendOperation::ADD;
            d.depthTargetFormat = RenderFormat::D32_FLOAT;
            d.depthEnabled = true; d.depthWriteEnabled = false;
            d.depthFunction = RenderComparisonFunction::LESS_EQUAL;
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
