#pragma once

#include "common/rt64_plume.h"
#include "rt64_shader_common.h"

#include <utility>
#include <vector>

namespace RT64 {
    // Our water and scenery shaders read what a material does from a buffer, for
    // every pixel anew. Once a material is known, a program of its own with those
    // values built in draws the same picture in less time. Until it is ready, and
    // wherever it cannot be built, the general program draws.
    enum class Wr64SpecialKind { World, WorldDepth, Water };
    std::unique_ptr<RenderShader> wr64SpecialPixelShader(RenderDevice *device, Wr64SpecialKind kind,
        const void *library, size_t librarySize, const ShaderDescription &desc);

    // Numbers the materials met so far. Beyond its size none is added.
    template <uint32_t Size>
    struct Wr64SpecialSlots {
        std::vector<std::pair<uint64_t, uint32_t>> known; // Hash of the material, general variant.
        uint32_t find(const ShaderDescription &desc, uint32_t variant) {
            const std::pair<uint64_t, uint32_t> key{ desc.hash(), variant };
            for (uint32_t i = 0; i < known.size(); ++i) if (known[i] == key) return i;
            if (known.size() >= Size) return UINT32_MAX;
            known.push_back(key);
            return uint32_t(known.size() - 1);
        }
    };
}
