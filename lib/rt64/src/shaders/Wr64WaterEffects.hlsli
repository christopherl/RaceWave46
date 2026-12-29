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

// Waves run up the shore and pull back, not everywhere at once. Water and land
// share this rhythm.
float wr64ShoreLap(float2 p, float seconds) {
    const float phase = sin(p.x * 0.0071f + 1.7f * sin(p.y * 0.0053f)) + sin(p.y * 0.0083f);
    return 0.5f + 0.5f * sin(seconds * (13.0f / 64.0f) * 6.2831853f + phase * 3.0f);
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

float wr64CapCell(int2 cell) {
    const uint index = uint(cell.y) * WR64_CAP_WINDOW + uint(cell.x);
    return float((wr64CapCells[index >> 4][(index >> 2) & 3] >> ((index & 3) * 8)) & 0xFF) / 255.0f;
}

// Whitecaps and surf of the simulated ocean: solid while fresh, then torn
// into streaks that lie along the wind and travel with it.
// near returns how close breaking water is, without the streaks.
float wr64OceanFoam(float2 p, float2 slope, float footprint, out float near) {
    near = 0.0f;
    const float2 wind = wr64CapDrift.xy;
    const float2 q = float2(dot(p, wind) - wr64CapDrift.z, dot(p, float2(-wind.y, wind.x)));
    // Bend the cells' straight edges out of sight.
    const float2 bend = wr64FoamNoise2(q * 0.017f) - 0.5f;
    const float2 local = (p + bend * 90.0f + slope * 30.0f) * wr64CapMap.z - 0.5f - wr64CapMap.xy;
    if (any(local < 0) || any(local >= float(WR64_CAP_WINDOW - 1))) return 0;
    const int2 cell = int2(local);
    float2 f = local - float2(cell);
    f = f * f * (3.0f - 2.0f * f);
    float cover = lerp(lerp(wr64CapCell(cell), wr64CapCell(cell + int2(1, 0)), f.x),
        lerp(wr64CapCell(cell + int2(0, 1)), wr64CapCell(cell + int2(1, 1)), f.x), f.y);
    const float2 rim = min(local, float(WR64_CAP_WINDOW - 1) - local);
    cover *= saturate(min(rim.x, rim.y) / 8.0f);
    near = cover;
    if (cover < 0.03f) return 0;
    // Broad windrows carry on where the fine lace is too small to see.
    const float broadFade = saturate(1.8f - footprint * 0.045f);
    const float2 broad = abs(wr64FoamNoise2(q * float2(0.0045f, 0.021f) + 9.0f) * 2.0f - 1.0f);
    const float rows = lerp(0.5f, 1.0f - broad.x * 0.7f - broad.y * 0.3f, broadFade);
    cover *= 0.62f + 0.55f * rows;
    float lace = rows * 0.8f + 0.1f;
    const float detailFade = saturate(1.6f - footprint * 0.16f);
    [branch] if (detailFade > 0.0f) {
        const float2 streak = abs(wr64FoamNoise2(q * float2(0.016f, 0.052f) + 5.0f) * 2.0f - 1.0f);
        const float2 fine = abs(wr64FoamNoise2(q * float2(0.075f, 0.17f) + slope * 2.0f) * 2.0f - 1.0f);
        lace = lerp(lace, 1.0f - (streak.x * 0.44f + fine.x * 0.34f + fine.y * 0.22f), detailFade);
    }
    return smoothstep(0.98f - cover * 0.9f, 1.28f - cover * 0.8f, lace) * saturate(cover * 2.2f);
}

// How much farther than this surface the copied depth lies, along the view ray
// and as a share of the distance; nearer is negative.
float wr64DepthBehind(float4 position, float depth) {
#ifdef __spirv__
    const float w = 1.0f / position.w;
#else
    const float w = position.w;
#endif
    // Along one view ray depth is linear in the reciprocal distance.
    const float share = 1.0f + w * (depth - position.z) / wr64WaterDetailOptions.w;
    return share > 0.05f ? 1.0f / share - 1.0f : 19.0f;
}

// Another wave stands in front of this one. The bed still shows through that
// one, this wave does not. Folds of the same wave stay together.
bool wr64WaterCovered(float4 position, float3 worldPosition) {
    const float nearest = sampleBackgroundDepth(int2(position.xy), 1);
    if (!(nearest > 0.0f && nearest < position.z) || !(wr64WaterDetailOptions.w < 0.0f)) return false;
    return -wr64DepthBehind(position, nearest) * length(wr64Camera.xyz - worldPosition) > 10.0f;
}

#if defined(MULTISAMPLING)
Texture2DMS<float> wr64SceneDepth : register(t1, space3);
#else
Texture2D<float> wr64SceneDepth : register(t1, space3);
#endif

// The last bit of water above the ground is clear. Without it the coarse waves
// cut a hard, angular line into the beach.
float wr64WaterEdge(float4 position, float3 worldPosition) {
    if (gConstants.padding.z != WR64_WATER_EDGE_TAG || !(wr64WaterDetailOptions.w < 0.0f)) return 1.0f;
    const float behind = wr64SceneDepth.Load(int3(position.xy, 0)
#if defined(MULTISAMPLING)
        .xy, 0
#endif
        );
    if (!(behind > position.z) || behind >= 1.0f) return 1.0f;
    const float3 toEye = wr64Camera.xyz - worldPosition;
    const float through = length(toEye) * wr64DepthBehind(position, behind);
    // By depth over a beach; walls keep their line but for a narrow seam.
    const float depth = through * abs(normalize(toEye).y);
    const float edge = smoothstep(0.0f, 1.0f, max(depth / 4.5f, through / 26.0f));
    return lerp(1.0f, edge, saturate(asfloat(gConstants.padding.y)));
}

// How much of what stands in storm water still shows: the craft and the rider
// just below the surface do, and fade the deeper they are. Other waves are not
// part of the copied depth, so they stay hidden. Without a copy nothing shows.
float wr64StormClear(float4 position, float range) {
    const float behind = sampleBackgroundDepth(int2(position.xy), 1);
    if (!(behind > position.z) || behind >= 1.0f || !(wr64WaterDetailOptions.w < 0.0f)) return 0.0f;
    return 0.86f * exp(-range * wr64DepthBehind(position, behind) / 90.0f);
}

#include "Wr64WaterMood.hlsli"

void wr64WaterEffects(float4 position, Wr64WaterDetail detail, float3 worldPosition, float3 surfaceNormal,
    inout float4 color, inout float4 alpha) {
    const float amount = wr64WaterSunColor.w * saturate(detail.strength * 2.0f);
    const int mood = int(wr64WaterWind.z + 0.5f);
    if (!(amount > 0.0f || mood > 0) || !all(isfinite(color.rgb)) || !all(isfinite(surfaceNormal))) return;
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
    [branch] if (mood > 0) wr64WaterMood(mood, detail, p, n, v, range, light, color, alpha);
    if (!(amount > 0.0f)) return;
    float foam = 0.0f, foamLight = light;
    const float storm = wr64CapMap.w > 0.0f ? saturate(wr64CapDrift.w) : 0.0f;
    [branch] if (storm > 0.0f) {
        // Deep, almost black water.
        const float3 deep = float3(0.008f, 0.026f, 0.044f) + light * float3(0.060f, 0.130f, 0.175f);
        color.rgb = lerp(color.rgb, deep, storm * 0.88f);
        alpha.a = lerp(alpha.a, 1.0f - wr64StormClear(position, range), storm); // Waves hide what is behind them.
        foamLight = lerp(light, 0.52f, storm);
    }

    if (wr64FoamMap.w > 0.0f) {
        const float2 map = wr64FoamSample(p + detail.slope * 22.0f);
        if (map.x + map.y > 0.0f) {
            const float lap = wr64ShoreLap(p, seconds);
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

    [branch] if (wr64CapMap.w > 0.0f) {
        float near;
        foam = max(foam, wr64OceanFoam(p, detail.slope, detail.footprint, near) * amount);
        [branch] if (storm > 0.0f) {
            // Light finds its way through the thin water where a crest breaks:
            // teal right under the foam and down the face turned to the viewer.
            const float facing = smoothstep(-0.12f, 0.38f, dot(n.xz, v.xz) * rsqrt(max(dot(v.xz, v.xz), 1e-6f)));
            const float crest = smoothstep(0.05f, 0.20f, detail.crest) * 0.30f * detail.distanceFade;
            const float breaking = smoothstep(0.03f, 0.50f, near);
            const float grain = 0.45f + 0.9f * saturate(dot(detail.slope, detail.slope) * 12.0f);
            color.rgb += storm * saturate(breaking + crest) * facing * grain * float3(0.012f, 0.215f, 0.215f);
            // Torn off by the wind, fine spray hangs over it as a pale veil.
            const float2 along = wr64CapDrift.xy;
            const float2 q = float2(dot(p, along) - wr64CapDrift.z * 2.6f, dot(p, float2(-along.y, along.x)));
            const float2 veil = wr64FoamNoise2(q * float2(0.0065f, 0.017f) + 31.0f);
            const float spray = saturate(near * 1.5f) * smoothstep(0.30f, 0.85f, veil.x * 0.65f + veil.y * 0.35f) * storm * 0.42f;
            color.rgb = lerp(color.rgb, float3(0.36f, 0.45f, 0.53f), spray);
            alpha.a = lerp(alpha.a, 1.0f, spray);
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
        // Storm clouds hide the sun.
        const float glow = thin * facing * against * against * wr64WaterSun.w * amount * (1.0f - foam) * (1.0f - storm);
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
        // Its bubbles hide the water's own blue.
        const float3 tint = lerp(color.rgb * 1.3f, (foamLight * 1.3f + lerp(0.2f, 0.12f, storm)).xxx, 0.88f);
        // The reflected sky still goes on top and turns plain white lilac.
        color.rgb = lerp(color.rgb, saturate(tint) * lerp(float3(1.0f, 0.99f, 0.93f), float3(0.92f, 0.98f, 1.0f), storm), foam * 0.92f);
        alpha.a = lerp(alpha.a, 1.0f, foam * 0.85f);
    }
    color.rgb = saturate(color.rgb);
}
#endif
