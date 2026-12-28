#ifndef WR64_WATER_DETAIL_INCLUDED
#define WR64_WATER_DETAIL_INCLUDED

// Optional surface detail for the native water. It relights the native sheet
// and never moves it: wakes, spray, shadows and the watercraft all sit on the
// height the game produced (including Wave Roundness).
//
// The native look comes from one small glare picture, chosen per grid vertex
// from the wave slope. The same picture and the same slope mapping are used
// here per pixel, so each course keeps its own water color, light and mood.

// func_80050204: st = 1024 + 992 * n, n = -g / sqrt(1 + |g|^2), where g is the
// surface slope (x to s, z to t) times this gain. The native half texture
// scale then maps st to texels 16 +/- 15.5 of a 32x32 picture.
#define WR64_WATER_SLOPE_GAIN 3.45f
#define WR64_WATER_GLARE_CENTER 16.0f
#define WR64_WATER_GLARE_RADIUS 15.5f
// Every ripple repeats after this many seconds, so its clock can wrap.
#define WR64_WATER_DETAIL_PERIOD 64.0f

struct Wr64WaterDetail {
    float2 slope;     // Extra surface slope along world x and z.
    float strength;   // Zero keeps every native value untouched.
    float crest;      // Signed curvature of the native wave: crest above zero.
    float distanceFade;
    float footprint;  // World size of one pixel.
    float roughness;  // Slope variance per axis that the pixel averages out.
};

Wr64WaterDetail wr64WaterDetailEvaluate(float strength, float3 worldPosition, float3 camera,
    float crest, float footprint, float3 ripples) {
    Wr64WaterDetail detail;
    const bool valid = strength > 0.0f && all(isfinite(worldPosition)) && isfinite(footprint) && isfinite(crest);
    detail.strength = valid ? saturate(strength) : 0.0f;
    detail.crest = valid ? crest : 0.0f;
    detail.slope = float2(0.0f, 0.0f);
    detail.distanceFade = 0.0f;
    detail.roughness = 0.0f;
    detail.footprint = valid ? footprint : 0.0f;
    if (!valid) return detail;
    const float gain = detail.strength * 1.6f;
    detail.slope = ripples.xy * gain;
    detail.roughness = ripples.z * gain * gain;
    detail.distanceFade = saturate(1.25f - length(worldPosition - camera) / 2400.0f);
    return detail;
}

// Look the native glare picture up again for the combined slope. The picture
// is coarse and has hard edges, so the fine ripples only move it half as far. Coordinates
// that do not come from the native slope mapping are left alone.
float2 wr64WaterDetailTexcoord(Wr64WaterDetail detail, float2 uv) {
    if (detail.strength <= 0.0f) return uv;
    const float2 n = (uv - WR64_WATER_GLARE_CENTER) / WR64_WATER_GLARE_RADIUS;
    const float square = dot(n, n);
    if (!(square < 0.98f)) return uv;
    const float2 g = n * rsqrt(1.0f - square) - detail.slope * (WR64_WATER_SLOPE_GAIN * 0.5f);
    return WR64_WATER_GLARE_CENTER + WR64_WATER_GLARE_RADIUS * g * rsqrt(1.0f + dot(g, g));
}

float3 wr64WaterDetailNormal(Wr64WaterDetail detail, float3 normal) {
    if (detail.strength <= 0.0f) return normal;
    const float square = dot(normal, normal);
    if (!isfinite(square) || square < 1e-12f) return normal;
    float3 n = normal * rsqrt(square);
    if (n.y < 0.0f) n = -n;
    // Reflections react about twice as strongly as the glare picture does.
    return normalize(n - float3(detail.slope.x, 0.0f, detail.slope.y) * 0.5f);
}

// Everything added here is derived from the pixel's own native color: foam at
// dusk stays dusky, and fog or night courses do not receive white highlights.
void wr64WaterDetailShade(Wr64WaterDetail detail, inout float4 color, inout float4 alpha) {
    if (detail.strength <= 0.0f || !all(isfinite(color.rgb))) return;
    // Light shining through crests, deeper water in the troughs.
    // Native glints stay as they are, or the tint would turn them beige.
    const float water = saturate(1.8f - 2.0f * dot(color.rgb, float3(0.299f, 0.587f, 0.114f)));
    const float body = clamp(detail.crest, -0.12f, 0.12f) * detail.strength * water;
    color.rgb *= 1.0f + body * float3(0.7f, 1.3f, 1.2f);
    // Steep faces reach the rim of the glare picture, where another slope no
    // longer changes the lookup. A faint relief keeps their ripples visible.
    color.rgb *= 1.0f + clamp((detail.slope.x + detail.slope.y) * 0.9f, -0.14f, 0.14f) * water;
    // Foam only where the native wave is steep enough to break. The ripples
    // tear it into streaks instead of leaving a clean band.
    const float breaking = smoothstep(0.07f, 0.19f, detail.crest) * detail.distanceFade;
    if (breaking > 0.0f) {
        const float torn = saturate(breaking * 0.9f - 0.2f + (detail.slope.x + detail.slope.y) * 3.0f);
        const float foam = breaking * torn * detail.strength * 0.8f;
        const float light = dot(color.rgb, float3(0.299f, 0.587f, 0.114f));
        const float3 tint = lerp(color.rgb * 1.6f, (light * 1.5f + 0.08f).xxx, 0.65f);
        // Foam only ever brightens; it must not grey out a native glint.
        color.rgb = lerp(color.rgb, max(color.rgb, saturate(tint)), foam);
        alpha.a = lerp(alpha.a, 1.0f, foam * 0.6f);
    }
    color.rgb = saturate(color.rgb);
}
#endif
