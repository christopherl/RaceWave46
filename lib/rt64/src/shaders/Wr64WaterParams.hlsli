#ifndef WR64_WATER_PARAMS_INCLUDED
#define WR64_WATER_PARAMS_INCLUDED
#include "shared/rt64_wr64_rt_celestial.h"
#include "Wr64WaterDetail.hlsli"
#include "Wr64WaterRipples.hlsli"

// The native raster pipeline uses dual-source blending into one attachment.
// Wrapper entry points must preserve RasterPS's Vulkan output decorations;
// SV_TARGET1 alone denotes a second attachment instead of the blend factor.
#ifdef __spirv__
#define WR64_RT_COLOR_OUTPUT [[vk::location(0)]] [[vk::index(0)]]
#define WR64_RT_ALPHA_OUTPUT [[vk::location(0)]] [[vk::index(1)]]
#else
#define WR64_RT_COLOR_OUTPUT
#define WR64_RT_ALPHA_OUTPUT
#endif

#define WR64_FOAM_WINDOW 224
#define WR64_CAP_WINDOW 96
#define WR64_LAMPS 28

// Nearest lamps of the scenery, see rt64_wr64_lamps.h.
struct Wr64LampRecord {
    float4 at; // Position, strength.
    float4 color;
    float4 outward; // Across the ground, x and z; zero shines all around.
};

cbuffer Wr64ReflectionParams : register(b25, space0) {
    float4 wr64Camera;
    uint wr64DebugView;
    float wr64Strength;
    uint wr64Enabled;
    uint wr64SmoothNormals;
    uint4 wr64Sky;
    float4 wr64SkyCamera;
    float4 wr64SkyCloudParams;
    uint4 wr64SkyBackdrop;
    float4 wr64SkyBackdropCamera;
    float4 wr64CelestialProjection[3];
    uint4 wr64CelestialInfo;
    Wr64RTCelestialRecord wr64CelestialBodies[WR64_RT_CELESTIAL_MAX];
    uint4 wr64CelestialAlpha[WR64_RT_CELESTIAL_ALPHA_VECTORS];
    float4 wr64ShadowLight; // World direction toward light; strength in w.
    float4 wr64ShadowOptions; // Enabled, origin bias, maximum distance, reserved.
    uint4 wr64SceneOptions; // Beam count, actor count, actor racer mask, reliable bounds mask.
    float4 wr64ActorShadowBoundsMin[4];
    float4 wr64ActorShadowBoundsMax[4];
    float4 wr64AOOptions; // Enabled, short-ray radius, maximum attenuation, origin bias.
    float4 wr64QualityOptions; // Object/beam reflection distance, actor shadow ray count, reserved.
    float4 wr64WaterDetailOptions; // Surface detail strength, clock in seconds, curve amount, clip z of the camera.
    float4 wr64WaterClipUp; // Clip space change per unit of world height; used by Wr64WaterCurveGS.
    float4 wr64WaterSun; // Direction toward the light that glitters, strength in w.
    float4 wr64WaterSunColor; // Color; amount of the light and foam effects in w.
    float4 wr64FoamMap; // First cell x and z, cells per world unit, enabled.
    float4 wr64WaterWind; // Strength of the ripples and of the surf for this course, number of its look.
    float4 wr64CapMap; // The same for the foam of the simulated ocean.
    float4 wr64CapDrift; // Wind direction, distance drifted, share of the storm look.
    uint4 wr64FoamCells[WR64_FOAM_WINDOW * WR64_FOAM_WINDOW / 16]; // One byte per cell.
    uint4 wr64CapCells[WR64_CAP_WINDOW * WR64_CAP_WINDOW / 16];
    Wr64LampRecord wr64Lamps[WR64_LAMPS];
};

float wr64ReflectionMaxDistance() {
    const float value = wr64QualityOptions.x;
    // Zero preserves older callers and the validated default. Malformed
    // settings cannot produce an invalid ray interval or unbounded traversal.
    if (!isfinite(value) || value <= 0) return 30000.0f;
    return clamp(value, 7500.0f, 30000.0f);
}

// Call before any discard or divergent branch: this takes derivatives.
Wr64WaterDetail wr64WaterDetail(float3 worldPosition, float crest) {
    const float2 across = float2(length(ddx(worldPosition.xz)), length(ddy(worldPosition.xz)));
    const float footprint = max(across.x, across.y);
    // Supersampling covers part of a pixel stretched by a flat view.
    const float sharp = max(min(across.x, across.y), footprint * 0.5f);
    return wr64WaterDetailEvaluate(wr64Enabled != 0 ? wr64WaterDetailOptions.x : 0.0f,
        worldPosition, wr64Camera.xyz, crest, footprint, wr64WaterRipples(worldPosition.xz, sharp, wr64WaterWind.x));
}

#include "Wr64WaterEffects.hlsli"

uint wr64ActorShadowSampleCount() {
    const float value = wr64QualityOptions.y;
    if (!isfinite(value) || value <= 0) return 16;
    return uint(floor(clamp(value, 4.0f, 16.0f) * 0.25f + 0.5f)) * 4;
}
#endif
