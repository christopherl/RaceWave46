//
// RT64
//

#include "rt64_wr64_volume_clouds.h"

#include <vector>

#ifdef _WIN32
#include "plume_d3d12.h"
#include "shaders/FullScreenVS.hlsl.dxil.h"
#include "shaders/Wr64VolumeCloudsPS.hlsl.dxil.h"
#endif

namespace RT64 {
    static constexpr uint32_t NoiseSize = 256;

    struct Wr64VolumeClouds::Program {
        std::unique_ptr<RenderShader> vertex, pixel;
        std::unique_ptr<RenderPipeline> pipeline;
    };

    Wr64VolumeClouds::Wr64VolumeClouds() = default;
    Wr64VolumeClouds::~Wr64VolumeClouds() { waitForPending(); }

    bool Wr64VolumeClouds::prepare(RenderWorker *worker, const RenderPipelineLayout *layout) {
#ifdef _WIN32
        if (failed || layout == nullptr) return false;
        if (!program && !job.valid()) {
            RenderDevice *device = worker->device;
            job = std::async(std::launch::async, [device, layout]() -> std::unique_ptr<Program> {
                auto built = std::make_unique<Program>();
                built->vertex = device->createShader(FullScreenVSBlobDXIL, sizeof(FullScreenVSBlobDXIL), "VSMain", RenderShaderFormat::DXIL);
                built->pixel = device->createShader(Wr64VolumeCloudsPSBlobDXIL, sizeof(Wr64VolumeCloudsPSBlobDXIL), "PSMain", RenderShaderFormat::DXIL);
                if (!built->vertex || !built->pixel) return nullptr;
                RenderGraphicsPipelineDesc desc;
                desc.pipelineLayout = layout;
                desc.vertexShader = built->vertex.get();
                desc.pixelShader = built->pixel.get();
                desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
                desc.renderTargetFormat[0] = RenderFormat::R16G16B16A16_FLOAT;
                desc.renderTargetCount = 1;
                desc.cullMode = RenderCullMode::NONE;
                desc.depthEnabled = false;
                desc.depthWriteEnabled = false;
                desc.depthClipEnabled = false;
                desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
                built->pipeline = device->createGraphicsPipeline(desc);
                if (!built->pipeline || static_cast<D3D12GraphicsPipeline *>(built->pipeline.get())->d3d == nullptr) return nullptr;
                return built;
            });
        }
        if (!program) {
            if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            try { program = job.get(); } catch (...) { program.reset(); }
            if (!program) { failed = true; return false; }
        }
        if (!noise) {
            for (size_t i = 0; i < pictures.size(); ++i) {
                pictures[i] = worker->device->createTexture(RenderTextureDesc::ColorTarget(Width, Height, RenderFormat::R16G16B16A16_FLOAT));
                if (!pictures[i]) { failed = true; return false; }
                const RenderTexture *color = pictures[i].get();
                targets[i] = worker->device->createFramebuffer(RenderFramebufferDesc(&color, 1));
            }
            noise = worker->device->createTexture(RenderTextureDesc::Texture2D(NoiseSize, NoiseSize, 1, RenderFormat::R16G16_UNORM));
            upload = worker->device->createBuffer(RenderBufferDesc::UploadBuffer(NoiseSize * NoiseSize * 4));
            auto *texels = upload ? static_cast<uint16_t *>(upload->map()) : nullptr;
            if (!noise || !texels) { failed = true; return false; }
            std::vector<uint16_t> values(NoiseSize * NoiseSize);
            uint32_t state = 0x2545F491u;
            for (auto &value : values) {
                state ^= state << 13; state ^= state >> 17; state ^= state << 5;
                value = uint16_t(state >> 16);
            }
            // The second channel is the next layer of a volume whose layers are
            // the same values moved by (37, 17): one fetch reads both.
            for (uint32_t y = 0; y < NoiseSize; ++y) for (uint32_t x = 0; x < NoiseSize; ++x) {
                texels[(y * NoiseSize + x) * 2] = values[y * NoiseSize + x];
                texels[(y * NoiseSize + x) * 2 + 1] = values[((y + 17) % NoiseSize) * NoiseSize + (x + 37) % NoiseSize];
            }
            upload->unmap();
            fresh = true;
        }
        return true;
#else
        return false;
#endif
    }

    void Wr64VolumeClouds::begin(RenderWorker *worker) {
        if (fresh) {
            fresh = false;
            worker->commandList->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(noise.get(), RenderTextureLayout::COPY_DEST));
            worker->commandList->copyTextureRegion(RenderTextureCopyLocation::Subresource(noise.get(), 0),
                RenderTextureCopyLocation::PlacedFootprint(upload.get(), RenderFormat::R16G16_UNORM, NoiseSize, NoiseSize, 1, NoiseSize, 0));
            worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(noise.get(), RenderTextureLayout::SHADER_READ));
            for (size_t i = 0; i < pictures.size(); ++i) {
                worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(pictures[i].get(), RenderTextureLayout::COLOR_WRITE));
                worker->commandList->setFramebuffer(targets[i].get());
                worker->commandList->clearColor(0, RenderColor(0.0f, 0.0f, 0.0f, 1.0f));
                worker->commandList->setFramebuffer(nullptr);
                worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(pictures[i].get(), RenderTextureLayout::SHADER_READ));
            }
        }
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS,
            RenderTextureBarrier(pictures[clock.writing].get(), RenderTextureLayout::COLOR_WRITE));
        worker->commandList->setFramebuffer(targets[clock.writing].get());
    }

    void Wr64VolumeClouds::draw(RenderWorker *worker) {
        const uint32_t wide = Width / Wr64VolumeCloudClock::Strips;
        worker->commandList->setViewports(RenderViewport(0, 0, float(Width), float(Height)));
        worker->commandList->setScissors(RenderRect(clock.firstStrip * wide, 0, (clock.firstStrip + clock.strips) * wide, Height));
        worker->commandList->setPipeline(program->pipeline.get());
        worker->commandList->drawInstanced(3, 1, 0, 0);
        worker->commandList->setFramebuffer(nullptr);
        worker->commandList->barriers(RenderBarrierStage::GRAPHICS,
            RenderTextureBarrier(pictures[clock.writing].get(), RenderTextureLayout::SHADER_READ));
    }

    void Wr64VolumeClouds::waitForPending() { if (job.valid()) job.wait(); }

    void Wr64VolumeClouds::reset() {
        if (job.valid()) { try { job.get(); } catch (...) {} }
        program.reset();
        failed = false;
    }
}
