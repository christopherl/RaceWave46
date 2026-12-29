// Relief of painted scenery. Its texture carries a height in alpha, 0.6 to 1 for
// metal and 0.5 to 1 for the rest, and says so with an alpha of its smallest
// levels that no other texture has.
// Opaque surfaces have no other use for that channel.
#ifndef WR64_RELIEF_INCLUDED
#define WR64_RELIEF_INCLUDED

static const float WR64_RELIEF_METAL = 0.7321f;
static const float WR64_CLOSE_SPAN = 160.0f; // World units of the first close layer.

// One axis of a coordinate in texels, repeated the way the tile says.
float wr64ReliefFold(float at, uint mode, float size, float scale, float limit) {
    size = size > 0.0f ? size * scale : limit;
    if (mode & G_TX_CLAMP) at = clamp(at, 0.5f, limit - 0.5f);
    if (mode & G_TX_MIRROR) {
        at -= floor(at / (size * 2.0f)) * size * 2.0f;
        return at > size ? size * 2.0f - at : at;
    }
    return at - floor(at / size) * size;
}

float4 wr64ReliefSample(RDPTile rdpTile, GPUTile gpuTile, float2 at, float mip) {
    const float2 size = gpuTile.textureDimensions.xy;
    at = float2(wr64ReliefFold(at.x, rdpTile.cms, rdpTile.masks, gpuTile.tcScale.x, size.x),
        wr64ReliefFold(at.y, rdpTile.cmt, rdpTile.maskt, gpuTile.tcScale.y, size.y));
    return gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].SampleLevel(gLinearWrapWrapSampler, at / size, mip);
}

// What a painted texture is made of.
#define WR64_RELIEF_NONE 0
#define WR64_RELIEF_IS_METAL 1
#define WR64_RELIEF_IS_DULL 2
#define WR64_RELIEF_IS_CLOTH 3
#define WR64_RELIEF_IS_SKIN 4
#define WR64_RELIEF_IS_HARD 5
#define WR64_RELIEF_IS_GROUND 6 // Sand, soil, snow and ice: no height, only close detail.

uint wr64ReliefKind(RenderParams rp, GPUTile gpuTile) {
    if (!renderFlagUsesTexture0(rp.flags) || !gpuTileFlagHasMipmaps(gpuTile.flags) || gpuTile.textureDimensions.z < 2.0f) return WR64_RELIEF_NONE;
    const int last = int(gpuTile.textureDimensions.z) - 1;
    const float mark = gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].Load(int3(0, 0, last)).a;
    if (abs(mark - WR64_RELIEF_METAL) < 0.0003f) return WR64_RELIEF_IS_METAL;
    const float byte = mark * 255.0f;
    const uint kind = abs(byte - 182.0f) < 0.08f ? WR64_RELIEF_IS_DULL : abs(byte - 190.0f) < 0.08f ? WR64_RELIEF_IS_GROUND : abs(byte - 174.0f) < 0.08f ? WR64_RELIEF_IS_CLOTH :
        abs(byte - 166.0f) < 0.08f ? WR64_RELIEF_IS_SKIN : abs(byte - 158.0f) < 0.08f ? WR64_RELIEF_IS_HARD : WR64_RELIEF_NONE;
    if (kind == WR64_RELIEF_NONE || last < 2 ||
        abs(gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].Load(int3(0, 0, last - 1)).a - mark) > 0.0003f) return WR64_RELIEF_NONE;
    return kind;
}

// Tilt of the surface along the texture's axes. False where there is nothing
// left to see of it. The color is that of the paint there.
bool wr64ReliefTilt(RenderParams rp, uint tileIndex, GPUTile gpuTile, bool fine, float2 uv, float2 ddxUV, float2 ddyUV, out float2 slope, out float3 color) {
    slope = 0.0f;
    color = 0.0f;
    RDPTile rdpTile = RDPTiles[tileIndex];
    if (!renderFlagDynamicTiles(rp.flags)) {
        rdpTile.cms = renderCMS0(rp.flags);
        rdpTile.cmt = renderCMT0(rp.flags);
    }
    // Read by the hardware: the filters of the console, which the color goes
    // through, would take most of the time of this shader three more times.
    const float2 shift = float2(rdpTile.shifts, rdpTile.shiftt) * gpuTile.tcScale;
    const float2 ddxTexel = ddxUV * shift, ddyTexel = ddyUV * shift;
    const float mip = max(0.25f * log2(max(dot(ddxTexel, ddxTexel) * dot(ddyTexel, ddyTexel), 1e-12f)), 0.0f);
    const float near = saturate(4.5f - mip);
    if (near <= 0.0f) return false;
    const OtherMode otherMode = { rp.omL, rp.omH };
    const bool half = gpuTileFlagShiftedByHalf(gpuTile.flags) && otherMode.textFilt() != G_TF_POINT;
    const float2 start = (uv * float2(rdpTile.shifts, rdpTile.shiftt) + (half ? 0.5f : 0.0f)) * gpuTile.tcScale -
        float2(rdpTile.uls, rdpTile.ult) * gpuTile.ulScale / 4.0f;
    const float reach = exp2(mip) * (fine ? 1.0f : 2.0f);
    const float4 here = wr64ReliefSample(rdpTile, gpuTile, start, mip);
    const float right = wr64ReliefSample(rdpTile, gpuTile, start + float2(reach, 0), mip).a;
    const float down = wr64ReliefSample(rdpTile, gpuTile, start + float2(0, reach), mip).a;
    slope = clamp(float2(right - here.a, down - here.a) * shift * ((fine ? 2.5f : 2.0f) / reach), -2.0f, 2.0f) * near;
    color = here.rgb;
    return true;
}

// For the scenery: whether it can shine like metal or not like stone and wood.
bool wr64ReliefSlope(RenderParams rp, uint tileIndex, float2 uv, float2 ddxUV, float2 ddyUV, out float2 slope, out float metal, out uint kind) {
    slope = 0.0f;
    const GPUTile gpuTile = GPUTiles[tileIndex];
    kind = wr64ReliefKind(rp, gpuTile);
    metal = kind == WR64_RELIEF_IS_METAL ? 1.0f : 0.0f;
    if (kind != WR64_RELIEF_IS_METAL && kind != WR64_RELIEF_IS_DULL) return false;
    float3 color;
    return wr64ReliefTilt(rp, tileIndex, gpuTile, metal > 0.0f, uv, ddxUV, ddyUV, slope, color);
}

// Close up a painted texture runs out of texels. Its own grain, laid over it once
// more and much smaller, continues it: one is no change. Costs nothing where the
// texture still has a texel for every pixel.
float wr64CloseDetail(uint tileIndex, float2 uv, float2 ddxUV, float2 ddyUV, float3 position, float3 normal, float3 ddxP, float3 ddyP) {
    const GPUTile gpuTile = GPUTiles[tileIndex];
    const RDPTile rdpTile = RDPTiles[tileIndex];
    const float2 shift = float2(rdpTile.shifts, rdpTile.shiftt) * gpuTile.tcScale;
    const float2 ddxTexel = ddxUV * shift, ddyTexel = ddyUV * shift;
    const float level = 0.25f * log2(max(dot(ddxTexel, ddxTexel) * dot(ddyTexel, ddyTexel), 1e-12f));
    const float blurred = saturate(-0.6f * level);
    [branch] if (blurred <= 0.0f) return 1.0f;
    const float3 side = abs(normal);
    const float2 plane = side.y > 0.55f ? position.xz : side.x > side.z ? position.zy : position.xy;
    const float footprint = sqrt(max(length(ddxP) * length(ddyP), 1e-9f));
    float detail = 1.0f;
    float span = WR64_CLOSE_SPAN;
    for (uint octave = 0; octave < 2; ++octave) {
        // Mirrored, so that no texture shows an edge.
        const float2 at = 1.0f - abs(2.0f * frac(plane / (2.0f * span)) - 1.0f);
        const float mip = max(log2(footprint * gpuTile.textureDimensions.x / span), 0.0f);
        const float seen = blurred * saturate(4.0f - mip);
        [branch] if (seen > 0.0f) {
            const float3 weights = float3(0.299f, 0.587f, 0.114f);
            const float fine = dot(gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].SampleLevel(gLinearWrapWrapSampler, at, mip).rgb, weights);
            const float broad = dot(gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].SampleLevel(gLinearWrapWrapSampler, at, mip + 4.0f).rgb, weights);
            detail *= lerp(1.0f, clamp((fine + 0.03f) / (broad + 0.03f), 0.45f, 1.7f), 0.75f * seen);
        }
        span *= 0.22f;
    }
    return detail;
}

float3 wr64ReliefNormal(float3 normal, float2 slope, float3 ddxP, float3 ddyP, float2 ddxUV, float2 ddyUV) {
    const float turn = ddxUV.x * ddyUV.y - ddyUV.x * ddxUV.y;
    if (abs(turn) < 1e-12f) return normal;
    const float side = turn < 0.0f ? -1.0f : 1.0f;
    const float3 along = (ddxP * ddyUV.y - ddyP * ddxUV.y) * side;
    const float3 across = (ddyP * ddxUV.x - ddxP * ddyUV.x) * side;
    const float a = dot(along, along), b = dot(across, across);
    if (a < 1e-20f || b < 1e-20f) return normal;
    return normalize(normal - along * (slope.x * rsqrt(a)) - across * (slope.y * rsqrt(b)));
}
#endif
