// Light shafts. Sunlight falls through gaps in the clouds, is cut by whatever
// throws a shadow, and shows most toward the sun. The air between the shafts
// stays clear: nothing is veiled. Drawn over the course, before the display.
#include "FbRendererCommon.hlsli"
#include "Wr64VolumeClouds.hlsli"
#include "Wr64RasterShadow.hlsli"

#if defined(MULTISAMPLING)
Texture2DMS<float> gBackgroundDepth : register(t2, space3);
float sceneDepth(int2 pixel) { return gBackgroundDepth.Load(pixel, 0); }
#else
Texture2D<float> gBackgroundDepth : register(t2, space3);
float sceneDepth(int2 pixel) { return gBackgroundDepth.Load(int3(pixel, 0)); }
#endif

#define SHAFT_REACH 6500.0f
#define SHAFT_STEPS 10

float shaftHash(int2 p) {
    uint n = (uint(p.x) * 0x9E3779B1u) ^ (uint(p.y) * 0x85EBCA77u);
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return float((n ^ (n >> 15)) & 0xFFFFu) / 65535.0f;
}

float shaftNoise(float2 p) {
    const float2 cell = floor(p), f = p - cell, s = f * f * (3.0f - 2.0f * f);
    const int2 c = int2(cell);
    return lerp(lerp(shaftHash(c), shaftHash(c + int2(1, 0)), s.x), lerp(shaftHash(c + int2(0, 1)), shaftHash(c + 1), s.x), s.y);
}

// Lit by the sun, or in the shadow of something.
float shaftOpen(float3 p) {
    const float4 clip = wr64ShadowMapClip(p);
    const float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
    if (any(uv <= 0.0f) || any(uv >= 1.0f) || clip.z <= 0.0f || clip.z >= 1.0f) return 1.0f;
    return wr64ShadowMap.SampleLevel(gNearestClampClampSampler, uv, 0) < clip.z - 0.0006f ? 0.0f : 1.0f;
}

float4 PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET0 {
    const float3 way = wr64VolumeView(position.xy), sun = FbParams.wr64ShaftSun.xyz, eye = FbParams.wr64ShaftEye.xyz;
    const float toward = dot(way, sun);
    float bright = FbParams.wr64ShaftEye.w * pow(saturate(0.5f + 0.5f * toward), 3.0f);
    if (bright < 0.01f) discard;

    // The clouds are far away, so their gaps stand around the sun like a fan and
    // stay where they are while the craft moves. Two fans drift past each other.
    const float3 side = normalize(cross(float3(0, 1, 0), sun)), top = cross(sun, side);
    const float2 across = float2(dot(way, side), dot(way, top));
    const float away = length(across);
    const float2 round = across / max(away, 1e-4f) * FbParams.wr64ShaftSun.w;
    const float time = FbParams.wr64ShaftDepth.w;
    const float broad = shaftNoise(round + float2(time * 0.045f, 7.0f)), fine = shaftNoise(round * 2.6f + float2(41.0f, time * -0.07f));
    // Close to the sun they run into one another.
    const float fan = smoothstep(0.50f, 0.80f, broad * 0.62f + fine * 0.38f) * smoothstep(0.05f, 0.30f, away);
    bright *= fan;
    if (bright < 0.004f) discard;

    // Along the camera's axis. Clear water writes no depth; its surface ends the view.
    const float under = sceneDepth(int2(position.xy)) - FbParams.wr64ShaftDepth.y;
    float far = abs(under) > 1e-9f ? FbParams.wr64ShaftDepth.x / under : SHAFT_REACH;
    far = far > 0.0f ? min(far / max(dot(way, normalize(FbParams.wr64CloudForward.xyz)), 0.1f), SHAFT_REACH) : SHAFT_REACH;
    const float above = max(eye.y - FbParams.wr64ShaftDepth.z, 5.0f);
    if (way.y < -1e-4f) far = min(far, above / -way.y);

    // How much of the way is lit. Interleaved, so that neighbors average out
    // what few steps miss.
    const float grain = frac(52.9829189f * frac(dot(floor(position.xy), float2(0.06711056f, 0.00583715f))));
    float sum = 0.0f, last = 0.0f;
    [loop] for (uint i = 0; i < SHAFT_STEPS; ++i) {
        const float next = far * pow((i + 1.0f) / SHAFT_STEPS, 1.5f);
        const float along = lerp(last, next, grain);
        sum += shaftOpen(eye + way * along) * exp(-along / 2600.0f) * (next - last);
        last = next;
    }
    // Over the light that is there, so bright places stay below white.
    const float shine = min(bright * (1.0f - exp(-sum / 700.0f)), 0.5f);
    return float4(FbParams.wr64ShaftLight.rgb * shine + (grain - 0.5f) / 255.0f, shine);
}
