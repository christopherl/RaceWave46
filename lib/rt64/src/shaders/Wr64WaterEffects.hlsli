#ifndef WR64_WATER_EFFECTS_INCLUDED
#define WR64_WATER_EFFECTS_INCLUDED
// Sun glitter, light shining through crests, and foam that stays on the water.
// Included by Wr64WaterParams.hlsli, which declares the constants used here.
// Takes no derivatives, so it may follow a discard.

// Two independent values for the price of one lookup.
float2 wr64FoamHash2(float2 p) {
    float3 q = frac(float3(p.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
    q += dot(q, q.yzx + 33.33f);
    return frac((q.xx + q.yz) * q.zy);
}

float2 wr64FoamNoise2(float2 p) {
    const float2 i = floor(p);
    float2 f = p - i;
    f = f * f * (3.0f - 2.0f * f);
    return lerp(lerp(wr64FoamHash2(i), wr64FoamHash2(i + float2(1, 0)), f.x),
        lerp(wr64FoamHash2(i + float2(0, 1)), wr64FoamHash2(i + float2(1, 1)), f.x), f.y);
}

// Wake in x, shore in y, both zero to one.
float2 wr64FoamCell(int2 cell) {
    const uint index = uint(cell.y) * WR64_FOAM_WINDOW + uint(cell.x);
    const uint value = (wr64FoamCells[index >> 4][(index >> 2) & 3] >> ((index & 3) * 8)) & 0xFF;
    return float2(value & 15, value >> 4) / 15.0f;
}

float2 wr64FoamSample(float2 p) {
    const float2 local = p * wr64FoamMap.z - 0.5f - wr64FoamMap.xy;
    if (any(local < 0) || any(local >= float(WR64_FOAM_WINDOW - 1))) return 0;
    const int2 cell = int2(local);
    const float2 f = local - float2(cell);
    const float2 value = lerp(lerp(wr64FoamCell(cell), wr64FoamCell(cell + int2(1, 0)), f.x),
        lerp(wr64FoamCell(cell + int2(0, 1)), wr64FoamCell(cell + int2(1, 1)), f.x), f.y);
    const float2 rim = min(local, float(WR64_FOAM_WINDOW - 1) - local);
    return value * saturate(min(rim.x, rim.y) / 12.0f);
}

void wr64WaterEffects(Wr64WaterDetail detail, float3 worldPosition, float3 surfaceNormal,
    inout float4 color, inout float4 alpha) {
    const float amount = wr64WaterSunColor.w * saturate(detail.strength * 2.0f);
    if (!(amount > 0.0f) || !all(isfinite(color.rgb)) || !all(isfinite(surfaceNormal))) return;
    const float square = dot(surfaceNormal, surfaceNormal);
    const float3 delta = wr64Camera.xyz - worldPosition;
    const float range = length(delta);
    if (square < 1e-12f || !(range > 1e-3f)) return;
    float3 n = surfaceNormal * rsqrt(square);
    if (n.y < 0.0f) n = -n;
    const float3 v = delta / range;
    const float2 p = worldPosition.xz;
    const float seconds = wr64WaterDetailOptions.y;
    const float turn = 6.2831853f;
    const float light = dot(color.rgb, float3(0.299f, 0.587f, 0.114f));
    float foam = 0.0f;

    if (wr64FoamMap.w > 0.0f) {
        const float2 map = wr64FoamSample(p + detail.slope * 40.0f);
        if (map.x + map.y > 0.0f) {
            // Waves run up the shore and pull back, not everywhere at once.
            const float phase = sin(p.x * 0.0071f + 1.7f * sin(p.y * 0.0053f)) + sin(p.y * 0.0083f);
            const float lap = 0.5f + 0.5f * sin(seconds * (13.0f / 64.0f) * turn + phase * 3.0f);
            const float shore = saturate(map.y * 1.5f - 0.50f + 0.35f * lap * map.y);
            const float cover = max(saturate(map.x * 1.15f), shore);
            // Thin bright walls around dark bubbles, as real foam breaks up.
            float lace = 0.55f;
            const float detailFade = saturate(1.6f - detail.footprint * 0.22f);
            [branch] if (cover > 0.02f && detailFade > 0.0f) {
                const float2 drift = detail.slope * 14.0f;
                const float2 coarse = abs(wr64FoamNoise2((p + drift) * 0.055f) * 2.0f - 1.0f);
                const float2 fine = abs(wr64FoamNoise2((p - drift) * 0.2f + 17.0f) * 2.0f - 1.0f);
                lace = lerp(0.55f, 1.0f - (coarse.x * 0.42f + fine.x * 0.36f + fine.y * 0.22f), detailFade);
            }
            foam = smoothstep(0.95f - cover, 1.3f - cover * 0.8f, lace) * saturate(cover * 2.0f) * amount;
        }
    }

    const float3 sun = wr64WaterSun.xyz;
    if (wr64WaterSun.w > 0.0f) {
        // Seen against the light, thin crests let it through.
        const float2 toSun = sun.xz * rsqrt(max(dot(sun.xz, sun.xz), 1e-6f));
        const float2 look = -v.xz * rsqrt(max(dot(v.xz, v.xz), 1e-6f));
        const float against = saturate(dot(look, toSun) * 0.6f + 0.4f);
        const float thin = smoothstep(0.012f, 0.11f, detail.crest) * detail.distanceFade;
        const float facing = saturate(0.45f + 2.2f * dot(n.xz, v.xz));
        const float glow = thin * facing * against * against * wr64WaterSun.w * amount * (1.0f - foam);
        const float dark = saturate(1.7f - 1.7f * light);
        color.rgb += glow * dark * (light * 1.5f + 0.04f) * float3(0.10f, 1.0f, 0.78f) * wr64WaterSunColor.rgb;

        // Glitter: which slope would mirror the sun, and how close is ours?
        const float3 h = v + sun;
        if (h.y > 0.02f) {
            const float2 slope = -n.xz / max(n.y, 0.2f) + detail.slope * 1.5f;
            const float2 miss = slope + h.xz / h.y;
            // The path stretches toward the sun and stays narrow across.
            const float along = dot(miss, toSun), across = dot(miss, float2(-toSun.y, toSun.x));
            const float2 off = float2(across * 0.8f, along * 0.45f);
            const float distance2 = dot(off, off);
            const float path = saturate(exp(-distance2 * 4.0f) * 1.1f - 0.1f) * saturate(1.5f - v.y);
            [branch] if (path > 0.01f) {
                // Small wind ripples below the size of the relit ones. Where
                // their slope happens to mirror the sun, a curved glint opens;
                // it is stretched across the view, as on real water.
                const float2 local = float2(dot(p, float2(-toSun.y, toSun.x)), dot(p, toSun) * 1.9f);
                float sparks = 0.0f, resolvedSum = 0.0f;
                [loop] for (int layer = 0; layer < 2; ++layer) {
                    const float scale = layer == 0 ? 0.16f : 0.055f;
                    const float resolved = saturate(1.8f - detail.footprint * scale * 1.1f);
                    // The fine layer alone is enough close by.
                    if (resolved <= 0.0f || resolvedSum >= 1.0f) continue;
                    const float2 q = local * scale + float(layer) * 31.7f + detail.slope * 4.0f;
                    const float2 micro = wr64FoamNoise2(q + seconds * float2(0.9f, 0.5f)) * 2.0f - 1.0f;
                    const float2 facet = micro * 0.62f + off;
                    sparks += exp(-dot(facet, facet) * 34.0f) * resolved;
                    resolvedSum += resolved;
                }
                // Unresolved ripples blur into an even shine far away.
                const float sheen = exp(-distance2 * 9.0f) * (0.16f + 0.44f * saturate(1.0f - resolvedSum * 0.6f));
                const float glint = saturate(sheen + sparks * path * 1.3f) * wr64WaterSun.w * amount * (1.0f - foam);
                color.rgb = lerp(color.rgb, max(color.rgb, wr64WaterSunColor.rgb), glint);
                alpha.a = lerp(alpha.a, 1.0f, glint);
            }
        }
    }
    if (foam > 0.0f) {
        // Foam takes the light of the water around it, so dusk stays dusky.
        const float3 tint = lerp(color.rgb * 1.5f, (light * 1.35f + 0.16f).xxx, 0.8f);
        color.rgb = lerp(color.rgb, max(color.rgb, saturate(tint)), foam * 0.9f);
        alpha.a = lerp(alpha.a, 1.0f, foam * 0.85f);
    }
    color.rgb = saturate(color.rgb);
}
#endif
