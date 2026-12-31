#pragma once

#include "common/rt64_plume.h"
#include "rt64_shader_common.h"

#include "common/rt64_wr64_program_store.h"

#include <unordered_map>

namespace RT64 {
    // Our water and scenery shaders read what a material does from a buffer, for
    // every pixel anew. Once a material is known, a program of its own with those
    // values built in draws the same picture in less time. Until it is ready, and
    // wherever it cannot be built, the general program draws.
    enum class Wr64SpecialKind { World, WorldDepth, Water };
    std::unique_ptr<RenderShader> wr64SpecialPixelShader(RenderDevice *device, Wr64SpecialKind kind,
        const void *library, size_t librarySize, const ShaderDescription &desc, uint32_t variant);

    // Numbers the materials met so far. Beyond its size none is added.
    template <uint32_t Size>
    struct Wr64SpecialSlots {
        std::unordered_map<uint64_t, uint32_t> known; // Hash of the material and its general variant.
        uint32_t find(const ShaderDescription &desc, uint32_t variant) {
            const uint64_t key = desc.hash() ^ (uint64_t(variant) + 1) * 0x9E3779B97F4A7C15ull;
            if (const auto it = known.find(key); it != known.end()) return it->second;
            if (known.size() >= Size) return UINT32_MAX;
            const uint32_t slot = uint32_t(known.size());
            known.emplace(key, slot);
            return slot;
        }
    };
}
