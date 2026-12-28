#include "rt64_wr64_water_depth.h"

#include "common/rt64_wr64_async_cache.h"
#ifdef _WIN32
#include "plume_d3d12.h"
#include "shaders/Wr64WaterReflectionVS.hlsl.dxil.h"
#include "shaders/Wr64WaterCurveGS.hlsl.dxil.h"
#endif

namespace RT64 {
    class Wr64WaterDepthPipelineCache {
    public:
        struct Result {
            std::unique_ptr<RenderShader> vertex, geometry;
            std::unique_ptr<RenderPipeline> pipeline;
        };
        static constexpr size_t Capacity = 4; // One per sample count.
        const void *device = nullptr, *layout = nullptr;
        Wr64AsyncCache<Result, Capacity> builds;
    };

    Wr64WaterDepthPipeline::Wr64WaterDepthPipeline() : cache_(std::make_unique<Wr64WaterDepthPipelineCache>()) { }
    Wr64WaterDepthPipeline::~Wr64WaterDepthPipeline() = default;
    void Wr64WaterDepthPipeline::waitForPending() { cache_->builds.waitForPending(); }
    void Wr64WaterDepthPipeline::reset() { cache_->builds.reset(); cache_->device = cache_->layout = nullptr; }

    const RenderPipeline *Wr64WaterDepthPipeline::get(RenderDevice *device, const RenderPipelineLayout *layout, const RenderMultisampling &samples) {
        if (!device || !layout) return nullptr;
        if (!cache_->device) { cache_->device = device; cache_->layout = layout; }
        if (cache_->device != device || cache_->layout != layout) return nullptr;
        const size_t key = samples.sampleCount >= 8 ? 3 : samples.sampleCount >= 4 ? 2 : samples.sampleCount >= 2 ? 1 : 0;
        const auto *result = cache_->builds.get(key, [device, layout, samples]() -> std::unique_ptr<Wr64WaterDepthPipelineCache::Result> {
#ifdef _WIN32
            auto built = std::make_unique<Wr64WaterDepthPipelineCache::Result>();
            built->vertex = device->createShader(Wr64WaterReflectionVSBlobDXIL, sizeof(Wr64WaterReflectionVSBlobDXIL), "VSMain", RenderShaderFormat::DXIL);
            built->geometry = device->createShader(Wr64WaterCurveGSBlobDXIL, sizeof(Wr64WaterCurveGSBlobDXIL), "GSMain", RenderShaderFormat::DXIL);
            if (!built->vertex || !built->geometry) return nullptr;
            static const RenderInputSlot slots[] = { RenderInputSlot(0, 16), RenderInputSlot(1, 8), RenderInputSlot(2, 16) };
            static const RenderInputElement elements[] = {
                RenderInputElement("POSITION", 0, 0, RenderFormat::R32G32B32A32_FLOAT, 0, 0),
                RenderInputElement("TEXCOORD", 0, 1, RenderFormat::R32G32_FLOAT, 1, 0),
                RenderInputElement("COLOR", 0, 2, RenderFormat::R32G32B32A32_FLOAT, 2, 0) };
            RenderGraphicsPipelineDesc d;
            d.pipelineLayout = layout;
            d.vertexShader = built->vertex.get(); d.geometryShader = built->geometry.get();
            d.inputSlots = slots; d.inputSlotsCount = uint32_t(std::size(slots));
            d.inputElements = elements; d.inputElementsCount = uint32_t(std::size(elements));
            d.renderTargetCount = 0;
            d.depthTargetFormat = RenderFormat::D32_FLOAT;
            d.depthEnabled = d.depthWriteEnabled = true;
            d.depthFunction = RenderComparisonFunction::LESS;
            d.depthClipEnabled = false; // As the water itself.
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
