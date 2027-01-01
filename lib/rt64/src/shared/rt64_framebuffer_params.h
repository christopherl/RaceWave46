//
// RT64
//

#pragma once

#include "shared/rt64_hlsl.h"

#ifdef HLSL_CPU
namespace interop {
#endif
    struct FramebufferParams {
        float2 resolution;
        float2 resolutionScale;
        float horizontalMisalignment;
        float wr64CloudBlend; // From the older picture of the clouds to the newer.
        float wr64CloudShown; // Zero leaves the sky as it is, one is the storm, two fair weather; see Wr64VolumeClouds.hlsli.
        float wr64Unused;
        float4 wr64CloudRight; // To the edge of the picture's height, in view space turned to the world.
        float4 wr64CloudUp;
        float4 wr64CloudForward;
        float4 wr64CloudDrift; // Kilometers the wind blew since either picture.
        float4 wr64CloudWrite; // Wind and growth of the picture being drawn.
        float4 wr64CloudFlash; // Light of a strike and where it is.
        float4 wr64CloudShape; // How open, how tall, how thick; how much they shine around the sun.
        float4 wr64CloudSun; // Toward it.
        float4 wr64CloudLit;
        float4 wr64CloudShade;
        // Wet surfaces; see Wr64GlossPS.hlsl.
        float4 wr64GlossEye; // The camera, and how glossy; zero is off.
        float4 wr64GlossSun; // Toward the light, and its strength.
        float4 wr64GlossSky; // In w the light of a strike.
        float4 wr64GlossHorizon; // In w how deep the folds of the riders are.
        float4 wr64GlossSea; // In w how much water darkens the paint.
        // Light shafts; see Wr64ShaftsPS.hlsl.
        float4 wr64ShaftEye; // The camera, and how strong.
        float4 wr64ShaftDepth; // Depth is x over distance plus y; the water's height; seconds.
        float4 wr64ShaftSun; // Toward it; how many gaps stand around it.
        float4 wr64ShaftLight; // In w how angry the volcano is; see rt64_wr64_volcano.h.
        float4 wr64Steam[8]; // Where lava meets the water, and how much steam.
    };
#ifdef HLSL_CPU
};
#endif