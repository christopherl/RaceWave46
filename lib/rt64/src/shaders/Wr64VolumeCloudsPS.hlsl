// Draws a strip of the picture of all clouds in the sky: a ray for every
// direction through a layer of noise.
#include "FbRendererCommon.hlsli"
#include "Wr64VolumeClouds.hlsli"
Texture2D<float4> wr64VolumeNoise : register(t82, space0);

float wr64VolumeNoiseAt(float3 p) {
    const float3 cell = floor(p);
    float3 f = p - cell;
    f = f * f * (3.0f - 2.0f * f);
    const float2 layers = wr64VolumeNoise.SampleLevel(gLinearWrapWrapSampler,
        (cell.xy + cell.z * float2(37.0f, 17.0f) + f.xy + 0.5f) / 256.0f, 0).rg;
    return lerp(layers.x, layers.y, f.z);
}

// p: kilometers that move with the wind, height in y. h: zero at the base, one at the top.
static const bool wr64Fair = FbParams.wr64CloudShape.x > 0.0f;
static const bool wr64Smoke = !wr64Fair && FbParams.wr64CloudShape.y > 0.0f;

float wr64VolumeDensity(float3 p, float h, uint octaves) {
    if (h <= 0.0f || h >= 1.0f) return 0.0f;
    if (wr64Smoke) p.xz = float2(p.x * 0.8f + p.z * 0.6f, (p.z * 0.8f - p.x * 0.6f) * 0.45f) * 0.75f; // Large, drawn out by the wind.
    // Broad towers and thin places.
    const float field = wr64VolumeNoiseAt(float3(wr64Fair ? float2(2.0f * p.x + p.z, 2.0f * p.z - p.x) * 0.22f : p.xz * 0.22f, 9.5f + FbParams.wr64CloudWrite.z * 0.25f));
    // Turned against the field, by whole numbers so that the wind can wrap.
    const float2 turned = wr64Fair ? float2(9.0f * p.x + 4.0f * p.z, 9.0f * p.z - 4.0f * p.x) : float2(4.0f * p.x + 3.0f * p.z, 4.0f * p.z - 3.0f * p.x);
    float3 q = float3(turned * 0.22f, p.y * (wr64Fair ? 2.2f : 1.1f)) + float3(0.0f, 0.0f, FbParams.wr64CloudWrite.z);
    float shape = 0.0f, weight = 0.5f;
    for (uint octave = 0; octave < octaves; ++octave) {
        const float value = wr64VolumeNoiseAt(q);
        // Round lumps that hang down, finer ones frayed.
        shape += weight * (octave < 2 ? 1.0f - abs(value * 2.0f - 1.0f) : value);
        q = q * 2.0f + float3(13.0f, 29.0f, 7.0f);
        weight *= 0.58f;
    }
    shape = (shape + weight * 0.9f) * 0.86f; // Left out octaves count as about their average.
    if (wr64Fair) {
        // Heaps with a flat base, wide below and narrow above.
        const float peak = FbParams.wr64CloudShape.y * (0.30f + 0.70f * saturate(field * 1.6f - 0.3f));
        const float heap = smoothstep(0.0f, 0.07f, h) * (1.0f - smoothstep(peak * 0.35f, peak, h));
        return saturate((shape + (field - 0.5f) * 1.20f - FbParams.wr64CloudShape.x - (1.0f - heap) * 0.45f) * 7.0f);
    }
    if (wr64Smoke) {
        // Banks with torn edges and sky between them, denser as the volcano rages.
        const float body = smoothstep(0.0f, 0.22f, h) * (1.0f - smoothstep(0.45f + 0.4f * field, 1.0f, h));
        return saturate((shape + (field - 0.5f) * 1.50f - 0.70f + 0.045f * FbParams.wr64CloudShape.y - (1.0f - body) * 0.50f) * 4.0f);
    }
    const float top = 0.45f + 0.55f * field;
    const float body = smoothstep(0.0f, 0.30f, h) * (1.0f - smoothstep(top * 0.6f, top, h));
    return saturate((shape + (field - 0.5f) * 0.95f - 0.47f - (1.0f - body) * 0.55f) * 5.0f);
}

float4 PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET0 {
    const uint Steps = 60;
    const float3 direction = wr64VolumeDirection(uv);
    const float from = wr64VolumeReach(direction.y, WR64_VOLUME_BASE), to = min(wr64VolumeReach(direction.y,
        wr64Fair ? lerp(WR64_VOLUME_BASE, WR64_VOLUME_TOP, min(FbParams.wr64CloudShape.y, 1.0f)) : WR64_VOLUME_TOP), from + 7.0f);
    const float stride = (to - from) / Steps;
    // Every other texel starts half a step later, so that neighbors average well.
    const uint2 at = uint2(position.xy);
    const float jitter = 0.25f + 0.5f * float((at.x + at.y) & 1u);
    const float3 sun = FbParams.wr64CloudSun.xyz;
    const float3 toLight = wr64Fair ? normalize(float3(sun.x, max(sun.y, 0.30f), sun.z)) : normalize(float3(0.45f, 1.0f, 0.30f));
    const float thick = wr64Fair ? FbParams.wr64CloudShape.z : 5.0f;
    float clear = 1.0f, daylight = 0.0f, glow = 0.0f, hidden = 0.0f, seen = 0.0f;
    for (uint i = 0; i < Steps && clear > 0.02f; ++i) {
        const float far = from + (i + jitter) * stride;
        const float2 ground = direction.xz * far;
        const float height = direction.y * far + dot(ground, ground) / (2.0f * WR64_VOLUME_BEND);
        const float3 p = float3(ground.x + FbParams.wr64CloudWrite.x, height, ground.y + FbParams.wr64CloudWrite.y);
        const float h = (height - WR64_VOLUME_BASE) / (WR64_VOLUME_TOP - WR64_VOLUME_BASE);
        const float density = wr64VolumeDensity(p, h, far < 4.0f ? 6 : 5);
        if (density <= 0.002f) continue;
        // How much cloud lies between here and the daylight above.
        float above = 0.0f, reach = 0.10f, last = 0.0f;
        [unroll] for (uint tap = 0; tap < 3; ++tap) {
            const float3 up = p + toLight * reach;
            above += wr64VolumeDensity(up, h + toLight.y * reach / (WR64_VOLUME_TOP - WR64_VOLUME_BASE), 3) * (reach - last);
            last = reach; reach *= 2.4f;
        }
        const float light = 0.60f * exp(-above * (wr64Fair ? 9.0f : 5.0f)) + 0.40f * exp(-above * 0.9f);
        const float take = 1.0f - exp(-density * stride * thick);
        const float amount = clear * take;
        daylight += amount * light * (wr64Fair ? 0.70f + 0.30f * saturate(h * 3.0f) : 0.55f + 0.45f * saturate(h * 2.0f));
        glow += amount * (0.35f + 0.65f * exp(-above * 1.2f)) * (1.0f - 0.55f * density);
        hidden += amount * (1.0f - exp(-far * 0.075f));
        seen += amount;
        clear -= amount;
    }
    // Gaps are as hazy as clouds at their distance.
    const float haze = saturate(wr64Fair ? hidden / max(seen, 1e-3f) : hidden + (1.0f - seen) * (1.0f - exp(-to * 0.06f)));
    return float4(daylight, glow, haze, clear);
}
