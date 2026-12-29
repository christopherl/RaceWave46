#ifndef WR64_RASTER_SHADOW_INCLUDED
#define WR64_RASTER_SHADOW_INCLUDED

// Light rows map presentation-time world coordinates to D3D NDC (z in 0..1).
cbuffer Wr64RasterShadowParams : register(b73, space0) {
    float4 wr64ShadowMapRows[4];
    float4 wr64ShadowMapOptions; // inverse size, normalized bias, water/solid strength
    float4 wr64ShadowMapLight;   // direction toward light, enabled
    float4 wr64CourseSun;        // tint of lit scenery, strength
    float4 wr64CourseShade;      // tint of scenery out of the sun, strength of the relief
    float4 wr64Shore;            // calm water level, reach, darkness, foam; none without reach
};
#ifndef WR64_SHADOW_CAPTURE
Texture2D<float> wr64ShadowMap : register(t74, space0);
#endif

float4 wr64ShadowMapClip(float3 worldPosition) {
    const float4 p = float4(worldPosition, 1);
    return float4(dot(wr64ShadowMapRows[0], p), dot(wr64ShadowMapRows[1], p),
        dot(wr64ShadowMapRows[2], p), dot(wr64ShadowMapRows[3], p));
}

#ifndef WR64_SHADOW_CAPTURE
float wr64RasterShadowCompare(int2 texel, float3 receiver, float2 depthGradient, uint width, uint height) {
    if (any(texel < 0) || texel.x >= int(width) || texel.y >= int(height)) return 0;
    const float2 texelUV = (float2(texel) + 0.5f) / float2(width, height);
    // Every loaded texel represents a different point on a sloped receiver.
    // Compare against that point's plane depth, including bilinear corner offsets.
    const float receiverDepth = receiver.z + dot(depthGradient, texelUV - receiver.xy);
    if (!isfinite(receiverDepth) || receiverDepth <= 0 || receiverDepth >= 1) return 0;
    const float depth = wr64ShadowMap.Load(int3(texel, 0));
    return isfinite(depth) && depth < receiverDepth ? 1.0f : 0.0f;
}

// The four texels from origin on, in one read: x (0,1), y (1,1), z (1,0), w (0,0).
float4 wr64RasterShadowCompare4(float2 origin, float3 receiver, float2 depthGradient, float2 size) {
    const float4 x = origin.x + float4(0, 1, 1, 0), y = origin.y + float4(1, 1, 0, 0);
    const float4 depth = receiver.z + depthGradient.x * ((x + 0.5f) / size.x - receiver.x) + depthGradient.y * ((y + 0.5f) / size.y - receiver.y);
    const float4 map = wr64ShadowMap.GatherRed(gLinearClampClampSampler, (origin + 1.0f) / size);
    return float4(map < depth) * float4(depth > 0.0f) * float4(depth < 1.0f) *
        float4(x >= 0.0f) * float4(y >= 0.0f) * float4(x < size.x) * float4(y < size.y);
}

float wr64RasterShadowBilinear(float2 uv, float3 receiver, float2 depthGradient, uint width, uint height) {
    const float2 texel = uv * float2(width, height) - 0.5f;
    const float2 origin = floor(texel), f = texel - origin;
    // Filter comparison results, never depth values: blended depths invent occluders.
    const float4 hit = wr64RasterShadowCompare4(origin, receiver, depthGradient, float2(width, height));
    return lerp(lerp(hit.w, hit.z, f.x), lerp(hit.x, hit.y, f.x), f.y);
}

// Three by three of the above, one texel apart: they share sixteen texels.
float wr64RasterShadowNine(float2 uv, float3 receiver, float2 depthGradient, uint width, uint height) {
    const float2 size = float2(width, height), texel = uv * size - 0.5f;
    const float2 origin = floor(texel) - 1.0f, f = texel - floor(texel);
    const float4 a = wr64RasterShadowCompare4(origin, receiver, depthGradient, size);
    const float4 b = wr64RasterShadowCompare4(origin + float2(2, 0), receiver, depthGradient, size);
    const float4 c = wr64RasterShadowCompare4(origin + float2(0, 2), receiver, depthGradient, size);
    const float4 d = wr64RasterShadowCompare4(origin + float2(2, 2), receiver, depthGradient, size);
    const float4 across = float4(1.0f - f.x, 1.0f, 1.0f, f.x), down = float4(1.0f - f.y, 1.0f, 1.0f, f.y);
    return dot(down, float4(dot(across, float4(a.wz, b.wz)), dot(across, float4(a.xy, b.xy)),
        dot(across, float4(c.wz, d.wz)), dot(across, float4(c.xy, d.xy))));
}

bool wr64RasterShadowPlaneGradient(float3 normal, out float2 gradient) {
    gradient = 0;
    const float3 xRow = wr64ShadowMapRows[0].xyz;
    const float3 yRow = wr64ShadowMapRows[1].xyz;
    const float3 zRow = wr64ShadowMapRows[2].xyz;
    const float3 scaleSquared = float3(dot(xRow, xRow), dot(yRow, yRow), dot(zRow, zRow));
    const float normalSquared = dot(normal, normal);
    if (!all(isfinite(normal)) || !all(isfinite(scaleSquared)) ||
        any(scaleSquared <= 1e-20f) || !isfinite(normalSquared) || normalSquared <= 1e-20f) return false;
    // The capture matrix is orthographic with orthogonal basis rows. Express
    // N dot dWorld = 0 in (texture U, texture V, depth) coordinates, then solve
    // for dDepth/dUV. The V sign includes the D3D texture-coordinate Y flip.
    const float3 plane = float3(2 * dot(normal, xRow), -2 * dot(normal, yRow), dot(normal, zRow)) / scaleSquared;
    const float facing = abs(dot(normal, zRow)) * rsqrt(normalSquared * scaleSquared.z);
    // A plane parallel to the light does not have a finite depth over this
    // footprint. Leave that degenerate receiver unattenuated rather than
    // substituting a flat comparison that would recreate self-shadow stripes.
    if (!all(isfinite(plane)) || !isfinite(facing) || facing < 1e-4f) return false;
    gradient = -plane.xy / plane.z;
    return all(isfinite(gradient));
}

float wr64RasterShadowCoverage(float3 worldPosition, float3 normal, bool water) {
    if (wr64ShadowMapLight.w != 1 || !all(isfinite(worldPosition))) return 0;
    const float4 clip = wr64ShadowMapClip(worldPosition);
    if (!all(isfinite(clip)) || clip.w <= 1e-6f) return 0;
    const float3 ndc = clip.xyz / clip.w;
    const float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
    if (any(uv <= 0) || any(uv >= 1) || ndc.z <= 0 || ndc.z >= 1) return 0;
    uint width, height;
    wr64ShadowMap.GetDimensions(width, height);
    if (width == 0 || height == 0) return 0;
    float2 depthGradient;
    if (!wr64RasterShadowPlaneGradient(normal, depthGradient)) return 0;
    const float2 invSize = 1.0f / float2(width, height);
    const float normalLength = dot(normal, normal);
    const float facing = all(isfinite(normal)) && normalLength > 1e-12f
        ? abs(dot(normal * rsqrt(normalLength), wr64ShadowMapLight.xyz)) : 1;
    const float bias = max(wr64ShadowMapOptions.y, 0) * (1 + 2 * (1 - saturate(facing)));
    float covered = 0;
    [branch] if (water) {
        // Most water is unshadowed. Thirteen single taps over the filter's
        // whole reach find that out before the 36 taps of the soft filter.
        const float3 receiver = float3(uv, ndc.z - bias);
        const float2 texel = uv * float2(width, height);
        float any13 = 0;
        [unroll] for (int j = -1; j <= 1; ++j)
            [unroll] for (int i = -1; i <= 1; ++i)
                any13 += wr64RasterShadowCompare(int2(floor(texel + float2(i, j) * 3.4f)), receiver, depthGradient, width, height);
        [unroll] for (int k = 0; k < 4; ++k)
            any13 += wr64RasterShadowCompare(int2(floor(texel + float2((k & 1) * 2 - 1, (k & 2) - 1) * 1.6f)), receiver, depthGradient, width, height);
        if (any13 == 0) return 0;
    }
    // Wider water filtering preserves the deliberately soft surface layer.
    if (water) {
        [unroll] for (int y = -1; y <= 1; ++y) {
            [unroll] for (int x = -1; x <= 1; ++x) {
                covered += wr64RasterShadowBilinear(uv + float2(x, y) * 2.5f * invSize,
                    float3(uv, ndc.z - bias), depthGradient, width, height);
            }
        }
    }
    else covered = wr64RasterShadowNine(uv, float3(uv, ndc.z - bias), depthGradient, width, height);
    const float edge = min(min(uv.x, uv.y), min(1 - uv.x, 1 - uv.y));
    return (covered / 9.0f) * saturate(edge / (8 * max(invSize.x, invSize.y)));
}

float wr64RasterWaterShadowTransmission(float3 worldPosition, float3 normal) {
    return 1 - clamp(wr64ShadowMapOptions.z, 0, 0.28f) * wr64RasterShadowCoverage(worldPosition, normal, true);
}

void wr64ApplyRasterShadowNativeWater(float transmission, inout float4 pixelColor, inout float4 pixelAlpha) {
    // Same weak transmission composition as the accepted RT water shadows.
    // Alpha here is the blend factor; pixelColor.a remains native coverage.
    if (transmission >= 1) return;
    const float alpha = saturate(pixelAlpha.a);
    const float combinedAlpha = 1 - transmission * (1 - alpha);
    pixelColor.rgb = transmission * alpha * pixelColor.rgb / max(combinedAlpha, 1e-8f);
    pixelAlpha.a = combinedAlpha;
}
#endif
#endif
