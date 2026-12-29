#ifndef WR64_LENS_INCLUDED
#define WR64_LENS_INCLUDED
// Drops on the camera after a hard landing. Each one bends the picture behind
// it like a small lens, then runs down and dries. Rain adds new ones all the
// time, each place at its own pace, and drives past the camera in the wind.

float4 wr64LensHash(float3 p) {
    float4 q = frac(p.xyzx * float4(0.1031f, 0.1030f, 0.0973f, 0.1099f));
    q += dot(q, q.wzxy + 33.33f);
    return frac((q.xxyz + q.yzzw) * q.zywx);
}

// One grid of drops. p: height is one. Returns offset, cover, light.
float4 wr64LensDrops(float2 screen, float shift, float aspect, float cells, float layer, float chance, float run, bool rain) {
    const float2 q = (screen + shift) * cells;
    float4 best = 0.0f;
    // Runs and wide drops reach into the cell below.
    [unroll] for (int up = 0; up < (rain && run == 0.0f ? 1 : 2); ++up) {
        const float2 cell = floor(q) - float2(0.0f, up);
        float age = gConstants.wr64LensAge, seed = gConstants.wr64LensSeed, period = 0.0f;
        if (rain) {
            const float4 pace = wr64LensHash(float3(cell, layer + 71.0f));
            period = lerp(2.0f, 5.0f, pace.x);
            const float turns = gConstants.wr64RainTime / period + pace.y;
            seed = floor(turns);
            age = (turns - seed) * period;
        }
        const float4 h = wr64LensHash(float3(cell, seed * 7.0f + layer));
        const float2 middle = (cell + 0.5f) / cells - shift;
        // Clear of the displays; fewer in front of the rider.
        const float2 away = (middle - float2(aspect * 0.5f, 0.55f)) / float2(aspect * 0.5f, 0.5f);
        const float open = step(0.20f + 0.5f / cells, middle.y) * step(middle.y, 0.90f - 0.7f / cells) * lerp(0.25f, 1.0f, saturate(dot(away, away) * 1.6f));
        if (h.x > chance * open) continue;
        const float4 k = wr64LensHash(float3(cell.yx, seed * 5.0f + layer + 31.0f));
        // They arrive within a moment and dry one after the other.
        const float born = k.x * 0.12f, life = rain ? period * lerp(0.45f, 0.95f, k.y) - born : lerp(0.9f, 3.0f, k.y);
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

void wr64LensAdd(inout float4 lens, float4 drops) {
    if (drops.z > lens.z) lens = drops;
}

float4 wr64Lens(float2 uv) {
    const float strength = gConstants.wr64LensStrength, rain = gConstants.wr64RainLens;
    const float aspect = gConstants.videoResolution.x / max(gConstants.videoResolution.y, 1.0f);
    const float2 p = float2(uv.x * aspect, uv.y);
    float4 lens = 0.0f;
    [branch] if (strength > 0.0f) {
        lens = wr64LensDrops(p, 0.0f, aspect, 6.0f, 1.0f, 0.42f * strength, 1.0f, false);
        wr64LensAdd(lens, wr64LensDrops(p, 0.37f, aspect, 12.0f, 2.0f, 0.34f * strength, 0.5f, false));
        wr64LensAdd(lens, wr64LensDrops(p, 0.71f, aspect, 27.0f, 3.0f, 0.24f * strength, 0.0f, false));
    }
    [branch] if (rain > 0.0f) {
        wr64LensAdd(lens, wr64LensDrops(p, 0.19f, aspect, 9.0f, 4.0f, 0.16f * rain, 0.8f, true));
        wr64LensAdd(lens, wr64LensDrops(p, 0.53f, aspect, 24.0f, 5.0f, 0.15f * rain, 0.0f, true));
    }
    // The first moment: a thin sheet of water shakes the edges of the picture.
    const float sheet = strength * saturate(1.0f - gConstants.wr64LensAge / 0.35f);
    const float2 out2 = (uv - 0.5f) * 2.0f;
    const float rim = saturate(dot(out2, out2) - 0.35f) * step(0.2f, uv.y);
    lens.xy += (1.0f - lens.z) * sheet * rim * 0.010f * float2(sin(p.y * 31.0f + p.x * 9.0f), sin(p.x * 23.0f - p.y * 13.0f));
    lens.x /= aspect;
    return lens;
}

float wr64RainNoise(float2 p, float layer) {
    // All four corners in one go.
    const float2 cell = floor(p), f = p - cell, u = f * f * (3.0f - 2.0f * f);
    float4 q = frac((float4(0.0f, 1.0f, 0.0f, 1.0f) + cell.x + layer) * 0.1031f);
    const float4 r = frac((float4(0.0f, 0.0f, 1.0f, 1.0f) + cell.y) * 0.1137f);
    q += (q * (r + 33.33f) + r * (q + 33.33f));
    const float4 v = frac((q + r) * (q + 1.7f));
    return lerp(lerp(v.x, v.y, u.x), lerp(v.z, v.w, u.x), u.y);
}

// One depth of the rain. q runs across the wind and along it.
float wr64RainLayer(float2 q, float columns, float rows, float speed, float chance, float thick, float layer) {
    const float column = floor(q.x * columns);
    const float2 own = frac(float2(0.7548777f, 0.5698403f) * (column + layer * 7.0f));
    const float along = (q.y - gConstants.wr64RainRun * speed) * rows * lerp(0.88f, 1.12f, own.x) + own.y * 19.0f;
    const float4 h = wr64LensHash(float3(column, floor(along), layer + 11.0f));
    if (h.x > chance) return 0.0f;
    const float f = frac(along), size = lerp(0.40f, 0.85f, h.y) * lerp(0.75f, 1.0f, gConstants.wr64RainGust);
    const float body = smoothstep(0.98f - size, 0.98f - size * 0.35f, f) * smoothstep(1.0f, 0.93f, f);
    // Never under a pixel wide; thinner streaks are fainter instead.
    const float pixel = 0.75f / max(gConstants.videoResolution.y, 1.0f);
    const float wide = max(thick, pixel);
    const float off = abs(frac(q.x * columns) - lerp(0.25f, 0.75f, h.z)) / columns;
    return body * saturate(1.4f - off / wide) * (thick / wide) * lerp(0.35f, 1.0f, h.w);
}

float3 wr64RainFall(float2 uv, float3 color) {
    const float rain = gConstants.wr64RainAir, gust = gConstants.wr64RainGust, time = gConstants.wr64RainTime;
    const float aspect = gConstants.videoResolution.x / max(gConstants.videoResolution.y, 1.0f);
    const float2 p = float2((uv.x - 0.5f) * aspect, uv.y - 0.5f);
    // Eddies ride on the wind and bend the streaks, each depth differently.
    const float curl = lerp(0.75f, 1.35f, gust);
    const float2 turn = float2(sin(p.y * 3.1f + time * 1.3f) + 0.6f * sin(p.x * 2.3f - p.y * 1.7f - time * 1.9f),
        sin(p.x * 2.7f - time * 1.1f) + 0.6f * sin(p.y * 2.9f + p.x * 1.3f + time * 1.7f)) * curl;
    float s, c;
    sincos(gConstants.wr64RainAngle, s, c);
    const float2 down = float2(s, c), across = float2(c, -s);
    const float2 nearP = p + turn * 0.045f, midP = p + turn.yx * float2(0.075f, -0.060f), farP = p - turn * 0.090f;
    const float2 n = float2(dot(nearP, across), dot(nearP, down)) + 8.0f;
    const float2 m = float2(dot(midP, across), dot(midP, down)) + 11.0f;
    const float2 d = float2(dot(farP, across), dot(farP, down)) + 14.0f;
    // The rain comes in sheets that sweep through the picture.
    const float run = gConstants.wr64RainRun;
    const float sheet = wr64RainNoise(float2(m.x * 2.6f, (m.y - run * 0.55f) * 1.1f), 41.0f);
    const float thin = wr64RainNoise(float2(d.x * 5.5f, (d.y - run * 0.40f) * 1.5f), 43.0f);
    const float dense = lerp(0.15f, 1.45f, smoothstep(0.28f, 0.72f, sheet * 0.65f + thin * 0.35f)) * lerp(0.75f, 1.15f, gust);
    float cover = wr64RainLayer(n, 17.0f, 1.5f, 1.25f, 0.30f * rain, 0.0013f, 1.0f) * 0.26f;
    cover += wr64RainLayer(m, 46.0f, 2.6f, 1.0f, 0.50f * rain, 0.0009f, 2.0f) * 0.42f * dense;
    cover += wr64RainLayer(d, 95.0f, 4.2f, 0.75f, 0.60f * rain, 0.0006f, 3.0f) * 0.46f * dense;
    cover += wr64RainLayer(d + 0.37f, 150.0f, 6.5f, 0.55f, 0.65f * rain, 0.0005f, 4.0f) * 0.42f * dense;
    // Between the drops hangs spray, torn into wisps along the wind.
    cover += rain * smoothstep(0.22f, 0.70f, sheet * thin) * lerp(0.03f, 0.14f, gust);
    // Rain only shows before something darker, so displays stay readable.
    const float dark = saturate(1.0f - max(color.r, max(color.g, color.b)));
    return color + saturate(cover) * dark * float3(0.66f, 0.76f, 0.85f);
}
#endif
