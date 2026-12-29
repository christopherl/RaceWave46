#ifndef WR64_VOLUME_CLOUDS_INCLUDED
#define WR64_VOLUME_CLOUDS_INCLUDED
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

// haze: the course's own sky in this direction, already as dark as the storm.
float3 wr64VolumeSky(float3 direction, float3 haze) {
    direction.y = max(direction.y, 0.0f);
    direction = normalize(direction);
    const float4 sky = wr64VolumeNow(direction);
    const float3 dark = float3(0.085f, 0.115f, 0.155f), bright = float3(0.70f, 0.79f, 0.86f), gap = float3(0.50f, 0.60f, 0.68f);
    float3 color = dark * (1.0f - sky.a) + (bright - dark) * sky.r + gap * sky.a;
    color += wr64VolumeFlash(direction) * sky.g;
    return saturate(lerp(color, haze, sky.b));
}
#endif
