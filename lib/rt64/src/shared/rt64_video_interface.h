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
        // Rain in the air and on the camera; zero is dry. Seconds for its fall.
        float wr64RainAir;
        float wr64RainLens;
        float wr64RainTime;
        // The wind in it: angle from straight down, distance fallen, gust.
        float wr64RainAngle;
        float wr64RainRun;
        float wr64RainGust;
        float wr64Flash; // Light of the lightning over the whole picture.
        // Glow around bright places, and the colors of the course; see Wr64PictureLook.hlsli.
        float wr64Glow;
        float wr64Grade;
        float wr64DarkR, wr64DarkG, wr64DarkB;
        float wr64BrightR, wr64BrightG, wr64BrightB;
        float wr64Saturation;
        float wr64Contrast;
    };
#ifdef HLSL_CPU
};
#endif
