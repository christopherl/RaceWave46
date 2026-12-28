//
// RT64
//

#pragma once

#include "shared/rt64_hlsl.h"

#ifdef HLSL_CPU
namespace interop {
#endif
    struct VideoInterfaceCB {
        float2 videoResolution;
        float2 textureResolution;
        float2 sourceUVOffset;
        float2 sourceUVScale;
        float gamma;
        // Water on the camera; no strength, no drops.
        float wr64LensAge;
        float wr64LensStrength;
        float wr64LensSeed;
    };
#ifdef HLSL_CPU
};
#endif
