#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_rt_sky.h"
#include "rt64_wr64_sky_detail_settings.h"

namespace RT64 {
    // The clouds drift by moving their texture coordinates, which jump back by
    // whole tiles now and then. The tile hides that; computed clouds need the
    // distance without the jumps.
    struct Wr64CloudDrift {
        static constexpr double TileU = 64.0, TileV = 32.0;
        double last[2] = {}, whole[2] = {};
        bool known = false;

        std::array<double, 2> advance(double u, double v) {
            const double now[2] = { u, v }, tile[2] = { TileU, TileV };
            for (int i = 0; i < 2; ++i) {
                if (!std::isfinite(now[i])) return { whole[0], whole[1] };
                if (known) whole[i] -= std::round((now[i] - last[i]) / tile[i]) * tile[i];
                // Far out, floats would lose the fine structure.
                if (std::abs(whole[i]) > 60000.0) whole[i] = 0.0;
                last[i] = now[i];
            }
            known = true;
            return { whole[0], whole[1] };
        }
    };

    struct Wr64SkyDetail {
        std::array<Wr64CloudDrift, 4> drift;

        template <typename Call, typename Draw, typename Params>
        void mark(const Call &call, const Draw &draw, Params &params, uint32_t projection) {
            const auto &d = call.callDesc;
            if (wr64RTBackdropSignature(d.triangleCount, d.colorCombiner.L, d.colorCombiner.H, d.otherMode.L, d.otherMode.H)) {
                params.wr64SkyU = -1.0e9f; // WR64_SKY_BACKDROP
                return;
            }
            if (!wr64RTSkySignature(d.triangleCount, d.colorCombiner.L, d.colorCombiner.H, d.otherMode.L, d.otherMode.H)) return;
            const size_t first = call.meshDesc.faceIndicesStart;
            if (first >= draw.faceIndices.size()) return;
            const size_t vertex = draw.faceIndices[first];
            if (vertex * 2 + 1 >= draw.tcFloats.size()) return;
            const auto whole = drift[projection % drift.size()].advance(draw.tcFloats[vertex * 2], draw.tcFloats[vertex * 2 + 1]);
            params.wr64SkyU = float(whole[0] + 0.5);
            params.wr64SkyV = float(whole[1]);
        }
    };
}
