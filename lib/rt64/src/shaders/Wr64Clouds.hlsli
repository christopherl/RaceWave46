#ifndef WR64_CLOUDS_INCLUDED
#define WR64_CLOUDS_INCLUDED
// The game's clouds are one 64x32 tile repeated over the whole sky. These take
// their place: computed cumulus fields that never repeat, below a thin veil.
// The tile still gives them their tone and the layer its drift. wr64SkyU is
// zero for every other draw.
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

float2 wr64CloudTurn(float2 p) {
    return float2(p.x * 1.62f - p.y * 1.18f, p.x * 1.18f + p.y * 1.62f) + 7.3f;
}

// Round lumps with creases between them, like cumulus. Detail smaller than a
// pixel fades to its average instead of flickering.
float wr64CloudPuffs(float2 p, float footprint, uint octaves) {
    float sum = 0.0f, weight = 0.5f;
    for (uint octave = 0; octave < octaves; ++octave) {
        const float fade = saturate(1.5f - footprint * 1.5f);
        const float lump = abs(wr64CloudNoise(p) * 2.0f - 1.0f);
        sum += weight * lerp(0.36f, lump, fade);
        p = wr64CloudTurn(p);
        footprint *= 2.0f;
        weight *= 0.5f;
    }
    return sum;
}

// Thickness of the cumulus layer: broad fields decide where clouds stand, the
// lumps shape them. Negative is open sky.
float wr64CloudMass(float2 p, float tile, float footprint, uint octaves) {
    const float field = wr64CloudNoise(p * 0.21f + 11.0f) * 0.62f + wr64CloudNoise(p * 0.53f + 31.0f) * 0.38f;
    return (field - 0.50f) * 1.55f + (wr64CloudPuffs(p * 0.80f, footprint * 0.80f, octaves) - 0.30f) * 0.95f + (tile - 0.5f) * 0.22f;
}

float4 wr64Clouds(float4 tile, float2 uv, float2 unwrap, float footprint) {
    const float Scale = 1.0f / 4.6f;
    const float2 p = (uv + unwrap) * Scale;
    const float size = footprint * Scale;
    const float2 bend = float2(wr64CloudNoise(p * 0.45f + 3.1f), wr64CloudNoise(p * 0.45f + 21.7f)) - 0.5f;
    const float2 q = p + bend * 0.9f;
    const float mass = wr64CloudMass(q, tile.a, size, 5);
    wr64CloudHere = saturate(mass + 0.5f);
    // Distant edges are softer than a pixel can show.
    const float soft = 0.16f + saturate(size) * 0.20f;
    const float cumulus = smoothstep(0.0f, soft, mass);
    // Light has to pass the cloud between here and the sun.
    const float2 toLight = float2(0.42f, 0.30f);
    const float shade = max(wr64CloudMass(q + toLight, tile.a, max(size, 0.12f), 3), 0.0f) * 0.60f +
        max(wr64CloudMass(q + toLight * 2.4f, tile.a, max(size, 0.30f), 2), 0.0f) * 0.40f;
    const float light = exp(-shade * 3.2f);
    const float core = smoothstep(0.10f, 0.75f, mass);
    const float body = lerp(0.70f, 1.10f, light) * lerp(1.04f, 0.90f, core);
    // A thin, high veil drawn out by the wind fills some of the open sky.
    const float2 wind = float2(p.x * 0.80f + p.y * 0.60f, p.y * 0.80f - p.x * 0.60f);
    const float strands = wr64CloudNoise(float2(wind.x * 0.16f, wind.y * 0.75f) + bend * 1.6f + 57.0f) * 0.65f +
        lerp(0.5f, wr64CloudNoise(float2(wind.x * 0.45f, wind.y * 2.3f) + bend * 2.0f + 83.0f), saturate(1.5f - size * 3.0f)) * 0.35f;
    const float veil = smoothstep(0.46f, 0.92f, strands) * 0.42f;
    // The tile's own shading is a blur; keep its tone, not its smears.
    // Where it is nearly transparent its color is black: thin cloud is bright.
    const float3 tone = lerp(0.95f, lerp(tile.rgb, sqrt(saturate(tile.rgb)), 0.75f), smoothstep(0.30f, 0.85f, tile.a) * 0.70f);
    // Shadows take a little blue from the sky around them.
    const float3 cool = lerp(float3(0.93f, 0.98f, 1.07f), float3(1.0f, 1.0f, 1.0f), saturate(light * 1.3f));
    const float cover = cumulus * 0.97f + (1.0f - cumulus * 0.97f) * veil;
    const float3 color = lerp(tone * 1.04f, tone * body * cool, cumulus);
    return float4(saturate(color), cover);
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
