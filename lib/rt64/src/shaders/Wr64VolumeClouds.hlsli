#ifndef WR64_VOLUME_CLOUDS_INCLUDED
#define WR64_VOLUME_CLOUDS_INCLUDED
#include "Wr64Clouds.hlsli"
// Storm clouds with depth, read from pictures of the whole sky that
// Wr64VolumeCloudsPS.hlsl draws. Red: daylight, green: what lightning lights
// up, blue: how much haze hides, alpha: what still shows behind the clouds.
Texture2D<float4> wr64VolumeOlder : register(t80, space0);
Texture2D<float4> wr64VolumeNewer : register(t81, space0);

// Kilometers. The layer bends down with the horizon.
#define WR64_VOLUME_BASE 0.70f
#define WR64_VOLUME_TOP 2.30f
#define WR64_VOLUME_BEND 130.0f

// Rows are closer together near the horizon, where clouds are far away.
float2 wr64VolumePlace(float3 direction) {
    const float height = asin(clamp(direction.y, 0.0f, 1.0f)) / 1.57079633f;
    return float2(atan2(direction.x, direction.z) / 6.28318531f + 0.5f, sqrt(height));
}

float3 wr64VolumeDirection(float2 place) {
    const float around = (place.x - 0.5f) * 6.28318531f, height = place.y * place.y * 1.57079633f;
    return float3(sin(around) * cos(height), sin(height), cos(around) * cos(height));
}

// Distance to a height above the viewer.
float wr64VolumeReach(float rise, float height) {
    const float down = WR64_VOLUME_BEND * rise;
    return 2.0f * WR64_VOLUME_BEND * height / (sqrt(down * down + 2.0f * WR64_VOLUME_BEND * height) + down);
}

float4 wr64VolumePicture(Texture2D<float4> picture, float2 ground, float2 drift) {
    ground += drift;
    const float height = WR64_VOLUME_BASE - dot(ground, ground) / (2.0f * WR64_VOLUME_BEND);
    const float2 place = wr64VolumePlace(normalize(float3(ground.x, max(height, 0.0f), ground.y)));
    // Four neighbors at once take out the grain of the coarse steps.
    const float2 texel = float2(1.0f / 2048.0f, 1.0f / 512.0f);
    const float2 at = float2(place.x, clamp(place.y, 1.5f * texel.y, 1.0f - 1.5f * texel.y));
    return 0.25f * (picture.SampleLevel(gLinearWrapClampSampler, at + texel * float2(0.35f, 0.85f), 0) +
        picture.SampleLevel(gLinearWrapClampSampler, at + texel * float2(-0.85f, 0.35f), 0) +
        picture.SampleLevel(gLinearWrapClampSampler, at + texel * float2(-0.35f, -0.85f), 0) +
        picture.SampleLevel(gLinearWrapClampSampler, at + texel * float2(0.85f, -0.35f), 0));
}

float3 wr64VolumeView(float2 pixel) {
    const float2 size = FbParams.resolution * FbParams.resolutionScale;
    const float2 q = (pixel - size * 0.5f) * 2.0f / max(size.y, 1.0f);
    return normalize(FbParams.wr64CloudForward.xyz + FbParams.wr64CloudRight.xyz * q.x - FbParams.wr64CloudUp.xyz * q.y);
}

float4 wr64VolumeNow(float3 direction) {
    const float2 ground = direction.xz * wr64VolumeReach(direction.y, WR64_VOLUME_BASE);
    return lerp(wr64VolumePicture(wr64VolumeOlder, ground, FbParams.wr64CloudDrift.xy),
        wr64VolumePicture(wr64VolumeNewer, ground, FbParams.wr64CloudDrift.zw), FbParams.wr64CloudBlend);
}

float3 wr64VolumeFlash(float3 direction) {
    const float near = saturate(dot(direction.xz / max(length(direction.xz), 1e-4f), FbParams.wr64CloudFlash.yz));
    return FbParams.wr64CloudFlash.x * (0.16f + 0.95f * pow(near, 14.0f)) * float3(0.76f, 0.86f, 1.0f);
}

// Fair weather: color and cover of the layer, over sky and sun.
float4 wr64VolumeLayer(float3 direction, float cover) {
    direction = normalize(float3(direction.x, max(direction.y, 0.0f), direction.z));
    const float4 sky = wr64VolumeNow(direction);
    const float solid = 1.0f - sky.a, light = sky.r / max(solid, 1e-3f);
    const float toward = saturate(dot(direction, FbParams.wr64CloudSun.xyz) * 0.5f + 0.5f), low = 1.0f - saturate(FbParams.wr64CloudSun.y * 2.0f);
    // A low sun colors its own side of the sky most.
    const float3 lit = lerp(FbParams.wr64CloudLit.rgb, lerp(FbParams.wr64CloudShade.rgb, FbParams.wr64CloudLit.rgb, 0.45f + 0.55f * toward), low);
    float3 color = lerp(FbParams.wr64CloudShade.rgb, lit, saturate(light * 1.25f));
    // Thin cloud before the sun shines.
    color += FbParams.wr64CloudLit.rgb * FbParams.wr64CloudShape.w * pow(toward, 24.0f) * (0.25f + 0.75f * sky.a) * 0.6f;
    color += wr64VolumeFlash(direction) * sky.g / max(solid, 1e-3f);
    return float4(saturate(color), saturate(solid * 1.06f - 0.03f) * (1.0f - 0.80f * sky.b) * saturate(cover * 1.6f));
}

// The column that rises from the volcano. at: across from its summit and up, in
// widths of the crater. Color and cover.
float4 wr64VolcanoPlume(float2 at, float fury) {
    const float up = at.y, seconds = FbParams.wr64CloudLit.w;
    if (up < -0.5f || up > 9.0f || abs(at.x) > 11.0f) return 0.0f;
    // The wind takes it the farther the higher it is.
    const float rise = max(up, 0.0f), wide = 0.75f + 0.42f * rise, middle = 0.075f * rise * rise;
    float2 p = float2(at.x - middle, up - seconds * 0.16f) * 0.85f;
    float2 bend = float2(wr64CloudNoise(p * 0.55f + 40.0f), wr64CloudNoise(p * 0.55f + 90.0f)) - 0.5f;
    p += bend * 1.5f;
    // Round billows that roll upward, from large to small.
    float billow = 0.0f, weight = 0.5f; float2 q = p;
    [unroll] for (uint i = 0; i < 5; ++i) {
        billow += weight * (i < 3 ? 1.0f - abs(wr64CloudNoise(q) * 2.0f - 1.0f) : wr64CloudNoise(q));
        q = wr64CloudTurn(q); weight *= 0.55f;
    }
    const float body = 1.0f - abs(at.x - middle) / wide;
    const float cover = smoothstep(0.0f, 0.42f, body * 1.15f + (billow - 0.62f) * 1.5f) * smoothstep(-0.45f, 0.0f, up) * (1.0f - smoothstep(4.5f, 9.0f, up));
    // Lit by the lava below, on the left by what daylight is left.
    const float heat = exp(-rise * (1.15f - 0.22f * fury)) * (0.45f + 0.9f * billow);
    const float side = saturate(0.5f - (at.x - middle) / (wide * 1.6f));
    const float3 smoke = float3(0.075f, 0.046f, 0.044f) + FbParams.wr64CloudLit.rgb * 0.30f * side * smoothstep(0.40f, 0.95f, billow);
    return float4(smoke + float3(1.25f, 0.34f, 0.06f) * heat, cover * 0.97f);
}

// The crater: a red sky with banks of black smoke, lit from below.
float3 wr64VolcanoSky(float3 direction) {
    direction.y = max(direction.y, 0.0f);
    direction = normalize(direction);
    const float4 sky = wr64VolumeNow(direction);
    const float fury = FbParams.wr64CloudShape.y;
    const float3 summit = FbParams.wr64CloudSun.xyz;
    const float level = max(length(direction.xz), 1e-3f);
    const float2 way = summit.xz / max(length(summit.xz), 1e-3f), look = direction.xz / level;
    const float ahead = dot(look, way), toward = saturate(ahead * 0.5f + 0.5f);
    const float low = exp(-direction.y * direction.y * 3.2f); // Reaches above the ridges, which stand dark before it.
    const float3 gap = lerp(FbParams.wr64CloudShade.rgb, FbParams.wr64CloudLit.rgb, low) * (0.62f + 0.50f * toward);
    float3 color = gap * sky.a + lerp(float3(0.050f, 0.028f, 0.027f), FbParams.wr64CloudLit.rgb * 0.16f, low) * (1.0f - sky.a) + FbParams.wr64CloudLit.rgb * float3(0.80f, 0.66f, 0.62f) * sky.r;
    color += float3(0.80f, 0.17f, 0.04f) * sky.g * (0.10f + 0.10f * fury) * (0.35f + 0.90f * toward * toward);
    color += wr64VolumeFlash(direction) * sky.g;
    color = lerp(color, FbParams.wr64CloudLit.rgb * (0.50f + 0.30f * toward), sky.b * 0.70f);
    [branch] if (ahead > 0.0f) {
        const float size = max(FbParams.wr64CloudSun.w, 1e-3f);
        const float across = (look.x * way.y - look.y * way.x) / ahead * length(summit.xz);
        const float4 plume = wr64VolcanoPlume(float2(across, direction.y / level * length(summit.xz) - summit.y) / size, fury);
        color = lerp(color, plume.rgb, plume.a);
    }
    return saturate(color);
}

// haze: the course's own sky in this direction, already as dark as the storm.
float3 wr64VolumeSky(float3 direction, float3 haze) {
    [branch] if (FbParams.wr64CloudShape.y > 0.0f) return wr64VolcanoSky(direction);
    direction.y = max(direction.y, 0.0f);
    direction = normalize(direction);
    const float4 sky = wr64VolumeNow(direction);
    const float3 dark = float3(0.085f, 0.115f, 0.155f), bright = float3(0.70f, 0.79f, 0.86f), gap = float3(0.50f, 0.60f, 0.68f);
    float3 color = dark * (1.0f - sky.a) + (bright - dark) * sky.r + gap * sky.a;
    color += wr64VolumeFlash(direction) * sky.g;
    return saturate(lerp(color, haze, sky.b));
}
#endif
