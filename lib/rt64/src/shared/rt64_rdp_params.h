//
// RT64
//

#pragma once

#include "rt64_hlsl.h"

#ifdef HLSL_CPU
namespace interop {
#endif
    struct RDPParams {
        float4 primColor;
        float2 primLOD;
        float2 primDepth;
        float4 envColor;
        float4 fogColor;
        float4 blendColor;
        float3 keyCenter;
        float3 keyScale;
        int convertK[6];
        // Per draw, not per texture: a shared texture can also appear in 3D.
        uint wr64UiFilter;
        float wr64Shade; // Darkens a world draw in a storm; zero leaves it alone.
        // Clouds: whole tiles the texture has scrolled, plus a half in U. Zero
        // in U leaves a draw alone; see Wr64Clouds.hlsli.
        float wr64SkyU;
        float wr64SkyV;
        float wr64Spray; // One is a puff, two the jet of a craft; see Wr64Spray.hlsli.
        float wr64Unused[3]; // Keeps the size a multiple of 16 on both sides.
    };
#ifdef HLSL_CPU
};
#else
    // What wr64Shade does to a color. Darker is also bluer.
    float3 wr64StormTint(float shade) {
        return shade > 0.0f ? shade * lerp(float3(0.72f, 0.96f, 1.16f), 1.0f, shade) : 1.0f;
    }
#endif
