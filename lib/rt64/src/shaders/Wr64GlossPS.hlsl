// A film of water over riders and craft: mirrors sky and sea at grazing
// angles, catches the light and carries beads. Blended over the paint. Riders
// with painted relief also get folds and seams here, and cloth, skin and
// helmets each their own light; see riders.py.
#include "shared/rt64_other_mode.h"
#include "shared/rt64_raster_params.h"
#include "shared/rt64_render_flags.h"
#include "FbRendererCommon.hlsli"
#include "Wr64Relief.hlsli"

[[vk::push_constant]] ConstantBuffer<RasterParams> gConstants : register(b0, space0);

float hash(float2 p) {
    uint n = (uint(int(p.x)) * 0x9E3779B1u) ^ (uint(int(p.y)) * 0x85EBCA77u);
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return float((n ^ (n >> 15)) & 0xFFFFu) / 65535.0f;
}

// Slope of a bead of water around this point; fades where beads get too small.
float2 beads(float2 p, float pixels) {
    const float2 cell = floor(p);
    if (hash(cell) > 0.45f) return 0.0f;
    const float2 from = p - cell - float2(0.35f + 0.3f * hash(cell + 7.0f), 0.35f + 0.3f * hash(cell + 13.0f));
    const float size = 0.14f + 0.16f * hash(cell + 29.0f);
    const float way = length(from) / size;
    return way < 1.0f ? from / size * smoothstep(1.0f, 0.75f, way) * saturate(1.6f - pixels * 5.0f) : 0.0f;
}

float3 around(float3 way) {
    const float3 sky = lerp(FbParams.wr64GlossHorizon.rgb, FbParams.wr64GlossSky.rgb, saturate(way.y * 1.6f));
    return lerp(FbParams.wr64GlossSea.rgb, sky, smoothstep(-0.12f, 0.06f, way.y));
}

float4 PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0, float3 place : TEXCOORD1,
    float3 normal : TEXCOORD2, nointerpolation uint cull : TEXCOORD3, bool frontFace : SV_IsFrontFace) : SV_TARGET0 {
    const float size = length(normal);
    if ((cull && frontFace) || size < 1e-3f) discard;
    float3 n = normal / size;
    const float3 toEye = FbParams.wr64GlossEye.xyz - place;
    const float distance = length(toEye);
    const float near = smoothstep(3200.0f, 1200.0f, distance);
    const float strength = FbParams.wr64GlossEye.w * near, depth = FbParams.wr64GlossHorizon.w * near;
    if (strength <= 0.0f && depth <= 0.0f) discard;
    const float3 eye = toEye / max(distance, 1e-3f);
    const float2 ddxUV = ddx(uv), ddyUV = ddy(uv);
    const float3 ddxP = ddx(place), ddyP = ddy(place);

    // What the light makes of folds, seams and muscles.
    const uint instance = instanceRenderIndices[gConstants.renderIndex].instanceIndex;
    const uint tile = instanceRenderIndices[gConstants.renderIndex].rdpTileIndex;
    const RenderParams rp = DynamicRenderParams[instance];
    uint kind = wr64ReliefKind(rp, GPUTiles[tile]);
    if (kind < WR64_RELIEF_IS_CLOTH) kind = WR64_RELIEF_NONE;
    float3 light = 0.0f;
    float keep = 1.0f;
    [branch] if (kind != WR64_RELIEF_NONE && depth > 0.0f) {
        float2 slope;
        float3 paint;
        const float3 flat = n;
        if (wr64ReliefTilt(rp, tile, GPUTiles[tile], false, uv, ddxUV, ddyUV, slope, paint))
            n = wr64ReliefNormal(n, slope * depth, ddxP, ddyP, ddxUV, ddyUV);
        const float3 sun = FbParams.wr64GlossSun.xyz;
        const float open = lerp(0.45f, 1.0f, saturate(FbParams.wr64GlossSun.w));
        const float3 sky = normalize(float3(0.0f, 0.85f, 0.0f) + 0.5f * eye);
        const float change = 0.95f * open * (saturate(dot(n, sun)) - saturate(dot(flat, sun))) + 0.75f * dot(n - flat, sky);
        // Bodies are darker where they face the water, which the game leaves out.
        const float under = kind == WR64_RELIEF_IS_HARD ? 0.0f : 0.24f * saturate(0.30f - 0.70f * flat.y) * min(depth, 1.0f);
        keep = 1.0f - saturate(-change * 0.85f) * 0.75f;
        keep *= 1.0f - under;
        light = paint * saturate(change) * 0.75f;
        // Skin lets some light in, which comes out red where the shade begins.
        [branch] if (kind == WR64_RELIEF_IS_SKIN) {
            const float toward = dot(lerp(flat, n, 0.4f), sun);
            const float rim = pow(1.0f - saturate(dot(flat, eye)), 3.0f) * saturate(-dot(eye, sun));
            light += paint * float3(0.14f, 0.045f, 0.025f) * (open * min(depth, 1.0f) * (smoothstep(-0.45f, 0.0f, toward) * smoothstep(0.55f, 0.05f, toward) + rim));
        }
    }

    if (strength > 0.0f) {
        // Beads bend the surface along the texture's directions in the world.
        // They stay on skin and paint; cloth soaks them up.
        const float2 along = uv * 0.42f;
        const float pixels = max(length(ddx(along)), length(ddy(along)));
        float2 slope = pixels > 1e-6f ? beads(along, pixels) + 0.6f * beads(along * 2.3f + 5.0f, pixels * 2.3f) : 0.0f;
        if (kind == WR64_RELIEF_IS_CLOTH) slope = 0.0f;
        if (kind == WR64_RELIEF_IS_SKIN) slope *= 0.6f;
        const float3 side = normalize(cross(n, abs(n.y) < 0.9f ? float3(0, 1, 0) : float3(1, 0, 0)));
        n = normalize(n + (side * slope.x + cross(side, n) * slope.y) * 0.55f);

        // Mirror, tight glint and how tight, broad sheen.
        float4 film = float4(0.50f, 0.85f, 90.0f, 0.14f);
        if (kind == WR64_RELIEF_IS_CLOTH) film = float4(0.26f, 0.20f, 26.0f, 0.10f);
        if (kind == WR64_RELIEF_IS_SKIN) film = float4(0.30f, 0.34f, 38.0f, 0.12f);
        if (kind == WR64_RELIEF_IS_HARD) film = float4(0.62f, 1.10f, 170.0f, 0.12f);
        const float facing = saturate(dot(n, eye));
        const float fresnel = 0.035f + film.x * pow(1.0f - facing, 4.0f);
        const float3 way = reflect(-eye, n);
        float3 shine = around(way) * fresnel;
        const float toSun = saturate(dot(way, FbParams.wr64GlossSun.xyz));
        shine += FbParams.wr64GlossSun.w * lerp(FbParams.wr64GlossHorizon.rgb, 1.0f, 0.5f) *
            (film.y * pow(toSun, film.z) + film.w * pow(toSun, 10.0f));
        // An overcast sky is a light of its own, from straight above.
        shine += FbParams.wr64GlossSky.rgb * (film.x * 0.60f) * pow(saturate(way.y), 5.0f);
        shine += FbParams.wr64GlossSky.w * float3(0.8f, 0.9f, 1.0f) * pow(saturate(way.y * 0.6f + 0.4f), 3.0f);
        // Water darkens what it soaks.
        const float cover = saturate((fresnel + FbParams.wr64GlossSea.w) * strength);
        light = light * (1.0f - cover) + shine * strength;
        keep *= 1.0f - cover;
    }
    return float4(saturate(light), 1.0f - keep);
}
