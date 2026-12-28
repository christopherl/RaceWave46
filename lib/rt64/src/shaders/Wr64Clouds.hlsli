#ifndef WR64_CLOUDS_INCLUDED
#define WR64_CLOUDS_INCLUDED
// The game's clouds are one 64x32 tile repeated over the whole sky. Its shapes,
// colors and drift stay in charge; the structure inside them, the frayed edges
// and the light on them are computed. wr64SkyU is zero for every other draw.
#define WR64_SKY_BACKDROP -1.0e9f

float wr64CloudHash(uint h) {
    h ^= h >> 15; h *= 0xC2B2AE3Du;
    return float(h >> 16) / 65535.0f;
}

float wr64CloudNoise(float2 p) {
    const float2 base = floor(p);
    // Neighboring cells differ by a constant: two products serve all four.
    const uint x = uint(int(base.x)) * 0x9E3779B1u, y = uint(int(base.y)) * 0x85EBCA77u;
    const uint x1 = x + 0x9E3779B1u, y1 = y + 0x85EBCA77u;
    float2 f = p - base;
    f = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    return lerp(lerp(wr64CloudHash(x ^ y), wr64CloudHash(x1 ^ y), f.x),
        lerp(wr64CloudHash(x ^ y1), wr64CloudHash(x1 ^ y1), f.x), f.y);
}

// Shape of the cloud at this pixel, for the storm's gaps.
static float wr64CloudHere = 0.5f;

// Detail smaller than a pixel fades to its average instead of flickering.
float wr64CloudShape(float2 p, float footprint) {
    float sum = 0.0f, weight = 0.5f;
    for (uint octave = 0; octave < 5; ++octave) {
        const float fade = saturate(1.5f - footprint * 1.5f);
        if (fade <= 0.0f) { sum += weight * 2.0f * 0.5f; return sum; }
        sum += weight * lerp(0.5f, wr64CloudNoise(p), fade);
        p = float2(p.x * 1.62f - p.y * 1.18f, p.x * 1.18f + p.y * 1.62f) + 7.3f;
        footprint *= 2.0f;
        weight *= 0.5f;
    }
    return sum + weight;
}

float4 wr64Clouds(float4 tile, float2 uv, float2 unwrap, float footprint) {
    const float Scale = 1.0f / 4.6f;
    const float2 p = (uv + unwrap) * Scale;
    const float size = footprint * Scale;
    const float2 bend = float2(wr64CloudNoise(p * 0.45f + 3.1f), wr64CloudNoise(p * 0.45f + 21.7f)) - 0.5f;
    const float2 q = p + bend * 1.5f;
    // Billows: rounded lumps with sharp creases between them.
    const float shape = wr64CloudShape(q, size);
    wr64CloudHere = shape;
    const float lumps = 1.0f - abs(wr64CloudShape(q * 0.62f + 40.0f, max(size * 0.62f, 0.30f)) * 2.0f - 1.0f) * 1.6f;
    const float broad = wr64CloudNoise(p * 0.11f + 11.0f);
    const float mass = tile.a * 0.80f + 0.06f + (shape - 0.5f) * 1.25f + (lumps - 0.62f) * 0.28f + (broad - 0.5f) * 0.35f;
    const float cover = smoothstep(0.30f, 0.74f, mass);
    // The side facing the light is brighter, thick undersides are darker.
    const float toward = wr64CloudShape(q + float2(0.34f, 0.24f), max(size, 0.24f));
    const float relief = clamp((shape - toward) * 1.9f, -0.20f, 0.20f);
    const float body = lerp(1.08f, 0.86f, smoothstep(0.55f, 1.15f, mass));
    // The tile's own shading is a blur; keep its tone, not its smears.
    // Where it is nearly transparent its color is black: thin cloud is bright.
    const float3 tone = lerp(0.93f, lerp(tile.rgb, sqrt(saturate(tile.rgb)), 0.75f), smoothstep(0.30f, 0.85f, tile.a));
    return float4(saturate(tone * body * (1.0f + relief)), cover);
}

// Storm: where the clouds tear open, bright sky shows with glowing rims.
float3 wr64StormGap(float2 uv, float2 unwrap) {
    const float2 p = (uv + unwrap) / 4.6f;
    const float shape = wr64CloudHere;
    const float place = wr64CloudNoise(p * 0.030f + 5.0f) + (shape - 0.5f) * 0.50f;
    const float open = smoothstep(0.86f, 1.14f, place);
    const float rim = smoothstep(0.75f, 0.90f, place) * (1.0f - open) * saturate(shape * 2.0f - 0.7f);
    return open * float3(0.42f, 0.53f, 0.62f) + rim * float3(0.07f, 0.12f, 0.17f);
}

// Bit depth steps of the wide gradient become invisible.
float3 wr64Backdrop(float3 color, float2 pixel) {
    const float grain = frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f)))) - 0.5f;
    // The brightest blues lean toward azure; other skies are untouched.
    const float blue = saturate((color.b - max(color.r, color.g)) * 1.6f - 0.35f);
    color = lerp(color, color * float3(1.0f, 1.0f, 0.86f) + float3(0.02f, 0.13f, 0.0f) * color.b, blue);
    return color + grain / 255.0f;
}
#endif
