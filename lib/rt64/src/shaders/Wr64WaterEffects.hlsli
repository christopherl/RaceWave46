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
        const float2 map = wr64FoamSample(p + detail.slope * 22.0f);
        if (map.x + map.y > 0.0f) {
            // Waves run up the shore and pull back, not everywhere at once.
            const float phase = sin(p.x * 0.0071f + 1.7f * sin(p.y * 0.0053f)) + sin(p.y * 0.0083f);
            const float lap = 0.5f + 0.5f * sin(seconds * (13.0f / 64.0f) * turn + phase * 3.0f);
            const float shore = saturate(map.y * 1.5f - 0.50f + 0.35f * lap * map.y) * wr64WaterWind.y;
            const float cover = max(saturate(map.x * 1.15f), shore);
            // Thin bright walls around dark bubbles, as real foam breaks up.
            float lace = 0.55f;
            const float detailFade = saturate(1.6f - detail.footprint * 0.22f);
            [branch] if (cover > 0.02f && detailFade > 0.0f) {
                const float2 drift = detail.slope * 9.0f;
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
            const float2 miss = -n.xz / max(n.y, 0.2f) + detail.slope * 1.25f + h.xz / h.y;
            // The path stretches toward the sun and stays narrow across.
            const float2 off = float2(dot(miss, float2(-toSun.y, toSun.x)), dot(miss, toSun) * 0.5f);
            // Share of the ripples inside this pixel that mirror the sun. Up
            // close there is hardly any spread and single facets flash; far
            // away the same light arrives as an even, broader band.
            const float spread = 0.0011f + detail.roughness * 1.6f + min(detail.footprint, 40.0f) * 0.00035f;
            const float square = dot(off, off);
            const float mirror = 0.0085f / spread * exp(-0.5f * square / spread);
            // A little of it scatters around each flash, as in the eye.
            const float halo = 0.10f * exp(-0.5f * square / (spread * 5.0f + 0.004f));
            const float energy = (mirror + halo) * wr64WaterSun.w * amount * (1.0f - foam);
            if (energy > 0.003f) {
                const float glint = 1.0f - exp(-energy);
                // The brightest flashes burn out to white.
                const float3 shine = lerp(wr64WaterSunColor.rgb, 1.0f, saturate(energy * 0.4f));
                color.rgb = lerp(color.rgb, max(color.rgb, shine), glint);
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
