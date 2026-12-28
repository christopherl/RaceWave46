//
// RT64
//

#include "rt64_wr64_ripple_maps.h"

#include <cstring>

namespace RT64 {
    static constexpr uint32_t PlacementAlignment = 512;
    static constexpr uint32_t PitchAlignment = 256;
    static constexpr RenderFormat Format = RenderFormat::R16G16B16A16_SNORM;
    using Spectrum = Wr64RippleSpectrum;

    static uint32_t alignedTo(uint32_t value, uint32_t alignment) {
        return (value + alignment - 1) / alignment * alignment;
    }

    static uint32_t rowPitch(int mip) {
        return alignedTo(uint32_t(Spectrum::Size >> mip) * uint32_t(sizeof(Spectrum::Texel)), PitchAlignment);
    }

    bool Wr64RippleMaps::update(RenderWorker *worker, float newSeconds) {
        if (!upload) {
            cascadeBytes = 0;
            for (int mip = 0; mip < Spectrum::Mips; ++mip) {
                offsets[mip] = cascadeBytes;
                cascadeBytes = alignedTo(cascadeBytes + rowPitch(mip) * uint32_t(Spectrum::Size >> mip), PlacementAlignment);
            }
            for (auto &texture : textures) {
                texture = worker->device->createTexture(RenderTextureDesc::Texture2D(Spectrum::Size, Spectrum::Size, Spectrum::Mips, Format));
                if (!texture) return false;
            }
            upload = worker->device->createBuffer(RenderBufferDesc::UploadBuffer(uint64_t(cascadeBytes) * Spectrum::Cascades));
            if (!upload) return false;
            if (job.valid()) job.get();
            spectrum.update(newSeconds);
        }
        else if (job.valid()) job.get();
        else if (newSeconds == seconds) return true;
        auto *bytes = reinterpret_cast<uint8_t *>(upload->map());
        if (!bytes) return false;
        for (int cascade = 0; cascade < Spectrum::Cascades; ++cascade) for (int mip = 0; mip < Spectrum::Mips; ++mip) {
            const size_t size = size_t(Spectrum::Size >> mip);
            const auto &texels = spectrum.texels(cascade, mip);
            for (size_t row = 0; row < size; ++row)
                std::memcpy(bytes + size_t(cascadeBytes) * cascade + offsets[mip] + row * rowPitch(mip), &texels[row * size], size * sizeof(Spectrum::Texel));
        }
        upload->unmap();
        pending = true;
        if (newSeconds != seconds) {
            seconds = newSeconds;
            job = std::async(std::launch::async, [this, newSeconds] { spectrum.update(newSeconds); });
        }
        return true;
    }

    void Wr64RippleMaps::record(RenderWorker *worker) {
        if (!pending) return;
        pending = false;
        for (auto &texture : textures)
            worker->commandList->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(texture.get(), RenderTextureLayout::COPY_DEST));
        for (uint32_t cascade = 0; cascade < textures.size(); ++cascade) for (int mip = 0; mip < Spectrum::Mips; ++mip) {
            const uint32_t size = uint32_t(Spectrum::Size >> mip);
            worker->commandList->copyTextureRegion(RenderTextureCopyLocation::Subresource(textures[cascade].get(), mip),
                RenderTextureCopyLocation::PlacedFootprint(upload.get(), Format, size, size, 1,
                    rowPitch(mip) / uint32_t(sizeof(Spectrum::Texel)), uint64_t(cascadeBytes) * cascade + offsets[mip]));
        }
        for (auto &texture : textures)
            worker->commandList->barriers(RenderBarrierStage::GRAPHICS, RenderTextureBarrier(texture.get(), RenderTextureLayout::SHADER_READ));
    }
}
