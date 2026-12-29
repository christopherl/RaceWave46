#ifndef WR64_SPRAY_INCLUDED
#define WR64_SPRAY_INCLUDED
// The game's spray is a soft disk or band. This tears it into torn mist and
// single drops. uv: texels of its tile. kind: one for a puff, two for the jet.
// Two noises whose grids stand at an angle: one alone shows its square cells.
float wr64SprayNoise(float2 p) {
    const float2 q = float2(p.x * 0.788f - p.y * 0.616f, p.x * 0.616f + p.y * 0.788f) + 13.7f;
    return saturate((wr64CloudNoise(p) + wr64CloudNoise(q) - 1.0f) * 0.68f + 0.5f);
}

float wr64SprayTorn(float2 p) {
    return wr64SprayNoise(p) * 0.50f + wr64CloudNoise(wr64CloudTurn(p)) * 0.31f + wr64CloudNoise(wr64CloudTurn(wr64CloudTurn(p))) * 0.19f;
}

// Round drops, at most one in a cell, of different sizes. Returns their cover.
float wr64SprayDrops(float2 p, float amount, float pixels) {
    const float2 cell = floor(p);
    const uint seed = (uint(int(cell.x)) * 0x9E3779B1u) ^ (uint(int(cell.y)) * 0x85EBCA77u);
    if (wr64CloudHash(seed ^ 0x51u) > amount) return 0.0f;
    const float size = 0.09f + 0.20f * wr64CloudHash(seed ^ 0xA3u) * wr64CloudHash(seed ^ 0xB7u);
    const float2 middle = 0.3f + 0.4f * float2(wr64CloudHash(seed), wr64CloudHash(seed ^ 0x17u));
    // Never sharper than the picture can show.
    const float soft = max(pixels, 0.03f);
    return saturate((size - length(p - cell - middle)) / soft + 0.5f) * saturate(size / soft);
}

// Clear where it touches something solid, full a little in front of it.
// moved, camera: how RasterVS brought it closer, and the depth of the camera.
float wr64SpraySoft(float4 position, float behind, float moved, float camera) {
    if (!(camera < 0.0f) || behind >= 1.0f) return 1.0f;
#ifdef __spirv__
    float w = 1.0f / position.w;
#else
    float w = position.w;
#endif
    if (moved < -2.5e9f) w -= min(130.0f, w * 0.45f);
    // Along one view ray depth is linear in the reciprocal distance.
    const float share = 1.0f + w * (behind - position.z) / camera;
    return share > 0.05f ? smoothstep(0.0f, 28.0f, w * (1.0f / share - 1.0f)) : 1.0f;
}

void wr64Spray(float kind, float2 uv, float2 pixel, float age, float texelsPerPixel, inout float4 color) {
    const float time = float(FrParams.frameCount & 0xFFFFu) / 60.0f;
    const float cover = color.a;
    if (cover <= 0.004f) return;
    // All puffs share one tile: where they are and how old they are tells them apart.
    const float2 place = pixel / max(FbParams.resolution.y * FbParams.resolutionScale.y, 1.0f);
    float2 p, fine;
    float ends = 1.0f;
    if (kind > 1.5f) {
        // Water shoots along the band and frays at its sides and ends.
        p = float2(uv.x * 0.26f, uv.y * 0.11f - time * 5.5f);
        fine = float2(uv.x * 1.15f, uv.y * 0.55f - time * 21.0f);
        ends = smoothstep(0.0f, 9.0f, 63.0f - uv.y) * smoothstep(0.0f, 5.0f, min(uv.x, 31.0f - uv.x));
    }
    else {
        p = uv * 0.21f + place * 5.0f + float2(age * 7.0f, time * 0.9f);
        fine = uv * 0.95f + place * 23.0f + float2(age * 19.0f, time * 3.5f);
    }
    const float torn = wr64SprayTorn(p);
    // The band starts as a straight edge, which shows once the craft leaves the
    // water. Let it begin round and torn.
    const float side = uv.x - 15.5f;
    const float front = kind > 1.5f ? smoothstep(0.0f, 1.0f, (uv.y - 7.0f * torn - 0.05f * side * side) / 15.0f) : 1.0f;
    const float body = cover * ends * front;
    // Thin parts tear first. Drops fly where the mist is thin.
    const float mist = smoothstep(0.0f, 1.0f, saturate(body * 1.45f - torn * 0.90f + 0.16f)) * saturate(body * 2.0f) * front;
    const float amount = smoothstep(0.02f, 0.30f, body) * 0.55f;
    const float drops = max(wr64SprayDrops(fine * 0.8f, amount, texelsPerPixel * 0.8f), wr64SprayDrops(fine * 1.7f + 9.0f, amount, texelsPerPixel * 1.7f)) * (1.0f - mist);
    // Light falls through thin mist; thick mist has shaded folds.
    const float fold = lerp(wr64SprayNoise(p * 1.4f + 5.0f), torn, 0.45f);
    color.rgb = saturate(color.rgb * lerp(1.0f, 0.84f + 0.26f * fold, saturate(mist * 1.3f)) + drops * 0.10f);
    color.a = saturate(max(mist * 0.88f, drops * 0.90f));
}
#endif
