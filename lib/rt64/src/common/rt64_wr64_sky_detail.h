#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "rt64_wr64_rt_sky.h"
#include "rt64_wr64_sky_detail_settings.h"
#include "rt64_wr64_sky_motion.h"

namespace RT64 {
    struct Wr64SkyDetail {
        std::array<Wr64CloudDrift, 4> drift;

        bool enabled = true;

        void begin(uint32_t course) {
            enabled = wr64SkyDetailEnabled(course);
            for (auto &view : drift) view.begin();
        }

        // camera(vertex, x, z) reports the camera above the layer, or false
        // when the vertex is not in world space.
        template <typename Call, typename Draw, typename Params, typename Camera>
        void mark(Call &call, const Draw &draw, Params &params, uint32_t projection, const Camera &camera) {
            const auto &d = call.callDesc;
            if (wr64RTBackdropSignature(d.triangleCount, d.colorCombiner.L, d.colorCombiner.H, d.otherMode.L, d.otherMode.H)) {
                if (enabled) params.wr64SkyU = -1.0e9f; // WR64_SKY_BACKDROP
                return;
            }
            if (!wr64RTSkySignature(d.triangleCount, d.colorCombiner.L, d.colorCombiner.H, d.otherMode.L, d.otherMode.H)) return;
            const size_t first = call.meshDesc.faceIndicesStart;
            if (first + 18 > draw.faceIndices.size()) return;
            double points[18][4];
            for (size_t i = 0; i < 18; ++i) {
                const size_t vertex = draw.faceIndices[first + i];
                if (vertex * 2 + 1 >= draw.tcFloats.size() || vertex * 3 + 2 >= draw.posFloats.size()) return;
                points[i][0] = draw.posFloats[vertex * 3];
                points[i][1] = draw.posFloats[vertex * 3 + 2];
                points[i][2] = draw.tcFloats[vertex * 2];
                points[i][3] = draw.tcFloats[vertex * 2 + 1];
            }
            auto &view = drift[projection % drift.size()];
            Wr64SkyChart chart;
            double x = 0, z = 0;
            if (camera(size_t(draw.faceIndices[first]), x, z) && std::isfinite(x) && std::isfinite(z) &&
                Wr64SkyChart::fit(points, 18, chart)) call.wr64SkyMotion = view.advance(chart, x, z);
            if (!enabled) return;
            params.wr64SkyU = float(view.whole[0] + 0.5);
            params.wr64SkyV = float(view.whole[1]);
        }
    };

    // Between two native frames the layer stays where it is now, and only the
    // clouds on it move. That is exact at every point, also in the frame in
    // which the fan was put down elsewhere.
    template <typename Workload, typename Matched>
    bool wr64FinalizeSkyMotion(Workload &workload, const Matched &cameraMatched) {
        bool changed = false;
        auto &draw = workload.drawData;
        for (uint32_t f = 0; f < workload.fbPairCount; ++f) {
            auto &pair = workload.fbPairs[f];
            for (uint32_t p = 0; p < pair.projectionCount; ++p) {
                auto &projection = pair.projections[p];
                for (uint32_t c = 0; c < projection.gameCallCount; ++c) {
                    const auto &call = projection.gameCalls[c];
                    const auto &d = call.callDesc;
                    if (!call.wr64SkyMotion.valid || !wr64RTSkySignature(d.triangleCount,
                        d.colorCombiner.L, d.colorCombiner.H, d.otherMode.L, d.otherMode.H)) continue;
                    const size_t first = call.meshDesc.faceIndicesStart;
                    if (first + 18 > draw.faceIndices.size()) continue;
                    const bool matched = cameraMatched(projection.transformsIndex);
                    for (size_t i = 0; i < 18; ++i) {
                        const size_t vertex = draw.faceIndices[first + i];
                        if (vertex * 3 + 2 >= std::min(draw.posFloats.size(), draw.velFloats.size()) ||
                            vertex * 2 + 1 >= draw.tcVelFloats.size()) continue;
                        const auto motion = matched ? call.wr64SkyMotion.at(draw.posFloats[vertex * 3],
                            draw.posFloats[vertex * 3 + 2]) : std::array<double, 2>{};
                        for (int k = 0; k < 3; ++k) draw.velFloats[vertex * 3 + k] = 0.0f;
                        for (int k = 0; k < 2; ++k) draw.tcVelFloats[vertex * 2 + k] = float(motion[k]);
                        changed = true;
                    }
                }
            }
        }
        return changed;
    }
}
