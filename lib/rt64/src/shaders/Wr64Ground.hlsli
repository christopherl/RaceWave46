// Shape of loose ground: ripples and low dunes the wind leaves in sand, and soft
// drifts in snow. Computed from the place in the world, so it never repeats and
// needs no texture. Grass, soil and ice keep to their paint.
#ifndef WR64_GROUND_INCLUDED
#define WR64_GROUND_INCLUDED

// How far the ground is sand (x) or snow (y), told by the colors of its paint:
// the mean of the whole texture, and the place itself for tufts of grass.
float2 wr64GroundKind(uint tileIndex, float2 uv) {
    const GPUTile gpuTile = GPUTiles[tileIndex];
    const RDPTile rdpTile = RDPTiles[tileIndex];
    const float last = gpuTile.textureDimensions.z - 1.0f;
    const float3 mean = gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].Load(int3(0, 0, int(last))).rgb;
    const float2 at = (uv * float2(rdpTile.shifts, rdpTile.shiftt) - float2(rdpTile.uls, rdpTile.ult) / 4.0f) * gpuTile.tcScale;
    const float3 here = wr64ReliefSample(rdpTile, gpuTile, at, min(3.0f, last)).rgb;
    const float warm = (mean.r - mean.b) / max(mean.r, 0.02f);
    const float sand = smoothstep(0.02f, 0.05f, warm) * (1.0f - smoothstep(0.42f, 0.55f, warm)) * smoothstep(0.38f, 0.46f, mean.r) *
        smoothstep(-0.02f, 0.02f, here.r - here.g);
    const float snow = smoothstep(0.10f, 0.16f, -warm) * smoothstep(0.55f, 0.65f, mean.b) * smoothstep(0.45f, 0.65f, here.g);
    return float2(sand, snow);
}

// One train of ripples: a long slope to windward, a short one behind the crest.
// Bent by noise, broken into patches and gone before it is too fine to draw.
float2 wr64GroundRipples(float2 p, float2 wind, float span, float bend, float2 ddxP, float2 ddyP) {
    const float turns = 6.2831853f / span;
    const float step = span * 0.25f, scale = 0.21f / span;
    const float here = wr64FoamNoise2(p * scale).x;
    const float2 rise = float2(wr64FoamNoise2((p + float2(step, 0)) * scale).x - here, wr64FoamNoise2((p + float2(0, step)) * scale).x - here) / step;
    const float2 along = wind * turns + rise * bend;
    const float moved = length(float2(dot(ddxP, along), dot(ddyP, along)));
    const float seen = saturate(1.9f - moved * 0.95f);
    if (seen <= 0.0f) return 0.0f;
    const float phase = dot(p, wind) * turns + here * bend;
    return along / turns * ((cos(phase) + 0.38f * cos(2.0f * phase + 0.6f)) * seen);
}

// Slope of the ground along x and z.
float2 wr64GroundSlope(float2 kind, float2 p, float2 ddxP, float2 ddyP) {
    float2 slope = 0.0f;
    const float2 patches = wr64FoamNoise2(p * 0.0062f + 21.0f);
    [branch] if (kind.x > 0.0f) {
        slope += kind.x * lerp(0.35f, 1.0f, smoothstep(0.25f, 0.65f, patches.x)) * 0.12f *
            wr64GroundRipples(p, float2(0.87f, 0.49f), 11.0f, 9.0f, ddxP, ddyP);
        slope += kind.x * 0.10f * wr64GroundRipples(p + 300.0f, float2(0.96f, 0.28f), 120.0f, 6.0f, ddxP, ddyP);
    }
    [branch] if (kind.y > 0.0f) {
        slope += kind.y * 0.17f * wr64GroundRipples(p, float2(0.80f, 0.60f), 150.0f, 8.0f, ddxP, ddyP);
        slope += kind.y * smoothstep(0.35f, 0.75f, patches.y) * 0.12f *
            wr64GroundRipples(p + 90.0f, float2(0.94f, -0.34f), 38.0f, 7.0f, ddxP, ddyP);
    }
    return slope;
}

// Light on that shape, one is no change. The normal faces the viewer.
float wr64GroundLight(float2 kind, float strength, float3 position, float3 normal, float3 toEye, float open, float3 ddxP, float3 ddyP) {
    // Walls hold no loose ground, and what the waves reach is washed flat.
    float dry = smoothstep(0.45f, 0.80f, normal.y);
    if (wr64Shore.y > 0.0f) dry *= smoothstep(0.7f, 2.0f, (position.y - wr64Shore.x) / wr64Shore.y);
    if (dry <= 0.0f) return 1.0f;
    const float2 slope = wr64GroundSlope(kind, position.xz, ddxP.xz, ddyP.xz) * dry * strength;
    const float3 bent = normalize(normal - float3(slope.x, 0.0f, slope.y));
    const float3 sky = normalize(float3(0.0f, 0.85f, 0.0f) + 0.5f * toEye);
    const float change = 1.0f + open * (saturate(dot(bent, wr64ShadowMapLight.xyz)) - saturate(dot(normal, wr64ShadowMapLight.xyz))) +
        0.55f * dot(bent - normal, sky);
    return clamp(change, 0.55f, 1.45f);
}
#endif
