#ifndef WR64_LENS_INCLUDED
#define WR64_LENS_INCLUDED
// Drops on the camera after a hard landing. Each one bends the picture behind
// it like a small lens, then runs down and dries.

float4 wr64LensHash(float3 p) {
    float4 q = frac(p.xyzx * float4(0.1031f, 0.1030f, 0.0973f, 0.1099f));
    q += dot(q, q.wzxy + 33.33f);
    return frac((q.xxyz + q.yzzw) * q.zywx);
}

// One grid of drops. p: height is one. Returns offset, cover, light.
float4 wr64LensDrops(float2 screen, float shift, float aspect, float cells, float layer, float chance, float run) {
    const float age = gConstants.wr64LensAge;
    const float2 q = (screen + shift) * cells;
    float4 best = 0.0f;
    // Runs and wide drops reach into the cell below.
    [unroll] for (int up = 0; up < 2; ++up) {
        const float2 cell = floor(q) - float2(0.0f, up);
        const float4 h = wr64LensHash(float3(cell, gConstants.wr64LensSeed * 7.0f + layer));
        const float4 k = wr64LensHash(float3(cell.yx, gConstants.wr64LensSeed * 5.0f + layer + 31.0f));
        const float2 middle = (cell + 0.5f) / cells - shift;
        // Clear of the displays; fewer in front of the rider.
        const float2 away = (middle - float2(aspect * 0.5f, 0.55f)) / float2(aspect * 0.5f, 0.5f);
        const float open = step(0.20f + 0.5f / cells, middle.y) * step(middle.y, 0.90f - 0.7f / cells) * lerp(0.25f, 1.0f, saturate(dot(away, away) * 1.6f));
        if (h.x > chance * open) continue;
        // They arrive within a moment and dry one after the other.
        const float born = k.x * 0.12f, life = lerp(0.9f, 3.0f, k.y);
        const float t = age - born;
        if (t <= 0.0f || t >= life) continue;
        const float size = lerp(0.14f, 0.34f, h.y * h.y) * smoothstep(0.0f, 0.06f, t) * (1.0f - smoothstep(life * 0.55f, life, t));
        const float slide = run * k.z * t * t * 0.35f;
        float2 d = q - (cell + float2(lerp(0.36f, 0.64f, h.z), lerp(0.30f, 0.50f, h.w)) + float2(0.0f, min(slide, 0.9f)));
        // Heavier below, and never quite round.
        d.y *= d.y < 0.0f ? 1.0f / (1.0f + min(slide, 0.9f) * 0.9f) : 1.12f;
        const float angle = atan2(d.y, d.x);
        const float edge = size * (1.0f + 0.13f * sin(angle * 2.0f + k.w * 6.28f) + 0.03f * sin(angle * 3.0f + h.w * 6.28f));
        const float r = length(d) / max(edge, 1e-4f);
        if (r >= 1.0f) continue;
        const float cover = 1.0f - smoothstep(0.80f, 1.0f, r);
        const float bend = r * r * 0.75f + 0.25f;
        const float shine = smoothstep(0.30f, 0.0f, length(d / edge - float2(-0.36f, -0.42f)));
        const float light = shine * 0.55f - smoothstep(0.55f, 0.98f, r) * 0.20f * (0.4f + 0.6f * saturate(-d.y / edge + 0.3f)) + 0.10f * smoothstep(0.5f, 0.95f, r) * saturate(d.y / edge);
        if (cover > best.z) best = float4(-d / cells * bend * 2.6f, cover, light);
    }
    return best;
}

float4 wr64Lens(float2 uv) {
    const float strength = gConstants.wr64LensStrength;
    const float aspect = gConstants.videoResolution.x / max(gConstants.videoResolution.y, 1.0f);
    const float2 p = float2(uv.x * aspect, uv.y);
    float4 lens = wr64LensDrops(p, 0.0f, aspect, 6.0f, 1.0f, 0.42f * strength, 1.0f);
    const float4 middle = wr64LensDrops(p, 0.37f, aspect, 12.0f, 2.0f, 0.34f * strength, 0.5f);
    if (middle.z > lens.z) lens = middle;
    const float4 fine = wr64LensDrops(p, 0.71f, aspect, 27.0f, 3.0f, 0.24f * strength, 0.0f);
    if (fine.z > lens.z) lens = fine;
    // The first moment: a thin sheet of water shakes the edges of the picture.
    const float sheet = strength * saturate(1.0f - gConstants.wr64LensAge / 0.35f);
    const float2 out2 = (uv - 0.5f) * 2.0f;
    const float rim = saturate(dot(out2, out2) - 0.35f) * step(0.2f, uv.y);
    lens.xy += (1.0f - lens.z) * sheet * rim * 0.010f * float2(sin(p.y * 31.0f + p.x * 9.0f), sin(p.x * 23.0f - p.y * 13.0f));
    lens.x /= aspect;
    return lens;
}
#endif
