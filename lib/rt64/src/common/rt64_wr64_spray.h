#pragma once

#include <cstdint>

#include "rt64_wr64_course_water.h"

namespace RT64 {
    inline Wr64PerCourse<bool> wr64SpraySetting{ false };

    enum class Wr64SprayKind : uint32_t { None, Puff, Jet };

    // The game draws its spray with one material: round puffs beside a craft,
    // one triangle each, and the jet behind it, whose vertices always lie in
    // four fixed banks, one for each craft.
    inline constexpr Wr64SprayKind wr64SprayKind(uint32_t ccL, uint32_t ccH, uint32_t omL, uint32_t omH,
        uint32_t tileWidth, uint32_t tileHeight, uint32_t firstVertexAddress) {
        if (ccL != 0xFC129825U || ccH != 0xFF33FFFFU || omL != 0x00504B50U || (omH & ~0xC0U) != 0x00082C3FU || tileWidth != 32) return Wr64SprayKind::None;
        if (tileHeight == 64 && firstVertexAddress >= 0x050091C0U && firstVertexAddress < 0x050095C0U) return Wr64SprayKind::Jet;
        if (tileHeight == 32 && (firstVertexAddress >> 24) == 5) return Wr64SprayKind::Puff;
        return Wr64SprayKind::None;
    }
}
