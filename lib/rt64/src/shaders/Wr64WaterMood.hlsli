#ifndef WR64_WATER_MOOD_INCLUDED
#define WR64_WATER_MOOD_INCLUDED
// A look of its own for the water of each course, below its foam and glitter.
// Included by Wr64WaterEffects.hlsli. Only colors: the surface never moves.

// The clock wraps, so everything drifts on circles that close with it.
float2 wr64MoodDrift(float turns, float reach) {
    float s, c;
    sincos(wr64WaterDetailOptions.y * turns * (6.2831853f / 64.0f), s, c);
    return float2(s, c) * reach;
}

// Net of light that the surface throws on the bed, seen through the water.
float wr64MoodCaustics(float2 p, float3 v, float2 slope, float footprint, float depth) {
    const float scale = 0.026f;
    const float fade = saturate(1.6f - footprint * scale * 3.0f);
    [branch] if (fade <= 0.0f) return 0.0f;
    // Bent by the surface, the view reaches the bed steeper than it came.
    const float2 bed = p - v.xz * (depth / sqrt(max(1.777f - dot(v.xz, v.xz), 0.1f))) + slope * depth * 0.5f;
    const float2 a = wr64FoamNoise2(bed * scale + wr64MoodDrift(3.0f, 1.9f));
    const float2 b = wr64FoamNoise2(float2(bed.y, -bed.x) * scale * 1.37f + (a - 0.5f) * 1.1f + wr64MoodDrift(-4.0f, 1.6f));
    const float2 ridge = 1.0f - abs(float2(a.x, b.x) * 2.0f - 1.0f);
    const float net = ridge.x * ridge.y;
    return (net * net * net + 0.35f * pow(ridge.y, 8.0f)) * fade;
}

// Broken ice: distance to the nearest cracks, and a number for each floe.
float2 wr64MoodFloes(float2 p) {
    const float2 cell = floor(p), f = p - cell;
    float first = 8.0f, second = 8.0f, id = 0.0f;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const float2 h = wr64FoamHash2(cell + float2(x, y));
        const float2 d = float2(x, y) + 0.15f + h * 0.7f - f;
        const float square = dot(d, d);
        if (square < first) { second = first; first = square; id = h.x; }
        else second = min(second, square);
    }
    return float2(sqrt(second) - sqrt(first), id);
}

// Light of the lamps nearby: a round pool below each, and its round image where
// the surface mirrors it. Only the side a lamp faces, so none shines through a wall.
float3 wr64MoodLamps(float3 place, float3 n, float2 slope, float3 v) {
    // Small ripples only fray the image; in full they would draw it out into a band.
    const float3 r = reflect(-v, normalize(n - float3(slope.x, 0.0f, slope.y) * 0.30f));
    float3 sum = 0.0f;
    for (int i = 0; i < WR64_LAMPS; ++i) {
        const Wr64LampRecord lamp = wr64Lamps[i];
        if (!(lamp.at.w > 0.0f)) break;
        const float3 to = lamp.at.xyz - place;
        const float across = dot(to.xz, to.xz);
        [branch] if (across < 1100.0f * 1100.0f) {
            const float2 out_ = lamp.outward.xy;
            const float front = dot(out_, out_) > 0.0f ? smoothstep(-6.0f, 30.0f, -dot(to.xz, out_)) : 1.0f;
            // Facets that lean toward the lamp catch more of it.
            const float lean = saturate(0.55f + 2.6f * dot(slope, to.xz) * rsqrt(across + 1.0f));
            const float pool = exp(-across / (2.0f * 165.0f * 165.0f)) * (0.18f + 0.60f * lean);
            const float along = max(dot(to, r), 0.0f);
            const float size = 24.0f + 0.055f * along;
            const float miss = dot(to, to) - along * along;
            const float image = exp(-miss / (size * size)) * saturate(1.25f - across / (880.0f * 880.0f));
            sum += lamp.color.rgb * ((pool + 1.15f * image) * front * lamp.at.w);
        }
    }
    // Many lamps together do not dazzle.
    return sum / (1.0f + 0.4f * max(sum.r, max(sum.g, sum.b)));
}

void wr64WaterMood(int mood, Wr64WaterDetail detail, float2 p, float3 n, float3 v, float range, float light,
    inout float4 color, inout float4 alpha) {
    const float2 slope = detail.slope;
    const float3 usual = color.rgb;
    const float usualCover = alpha.a;
    const float grazing = 1.0f - saturate(dot(n, v));
    // Faces turned to the viewer show the water's body, crests let light in.
    const float facing = saturate(0.5f + 1.8f * dot(n.xz, v.xz));
    const float crest = smoothstep(0.0f, 0.12f, detail.crest) * detail.distanceFade;
    float3 body = color.rgb;
    float share = 0.0f, cover = alpha.a;
    float3 glow = 0.0f;
    [branch] if (mood == 1) { // Dolphin Park: tropical lagoon.
        body = float3(0.00f, 0.21f, 0.26f) + light * float3(0.30f, 0.70f, 0.66f);
        share = 0.60f;
        glow = wr64MoodCaustics(p, v, slope, detail.footprint, 70.0f) * float3(0.42f, 0.62f, 0.50f) +
            crest * facing * float3(0.02f, 0.16f, 0.12f);
    }
    else if (mood == 2) { // Sunny Beach: crystal clear shallows.
        body = float3(0.00f, 0.17f, 0.22f) + light * float3(0.55f, 0.92f, 0.90f);
        share = 0.35f;
        cover = alpha.a * lerp(0.72f, 1.0f, grazing * grazing);
        glow = wr64MoodCaustics(p, v, slope, detail.footprint, 45.0f) * float3(0.80f, 0.76f, 0.56f);
    }
    else if (mood == 3) { // Sunset Bay: gold on the crests, amber below.
        const float2 sun = wr64WaterSun.xz * rsqrt(max(dot(wr64WaterSun.xz, wr64WaterSun.xz), 1e-6f));
        const float toward = wr64WaterSun.w > 0.0f ? saturate(dot(-v.xz * rsqrt(max(dot(v.xz, v.xz), 1e-6f)), sun)) : 0.3f;
        const float lit = smoothstep(0.0f, 1.0f, 0.18f + 3.0f * dot(n.xz + slope * 0.6f, -v.xz) + 0.38f * grazing);
        body = lerp(float3(0.21f, 0.070f, 0.045f) + light * float3(0.54f, 0.26f, 0.14f),
            float3(0.40f, 0.18f, 0.06f) + light * float3(0.86f, 0.52f, 0.22f), lit);
        share = 0.80f;
        cover = lerp(alpha.a, 1.0f, 0.5f);
        glow = (toward * toward * toward * grazing * 0.30f + crest * facing * 0.22f) * float3(1.0f, 0.52f, 0.14f);
    }
    else if (mood == 5) { // Drake Lake: still, dark, misty.
        body = float3(0.006f, 0.036f, 0.040f) + light * float3(0.13f, 0.22f, 0.21f);
        share = 0.78f;
        cover = lerp(alpha.a, 1.0f, 0.55f);
    }
    else if (mood == 6) { // Port Blue: deep harbor with films of oil.
        body = float3(0.006f, 0.050f, 0.140f) + light * float3(0.12f, 0.30f, 0.50f);
        share = 0.68f;
        cover = lerp(alpha.a, 1.0f, 0.45f);
        const float2 film = wr64FoamNoise2(p * 0.0045f + wr64MoodDrift(1.0f, 0.35f));
        const float2 swirl = wr64FoamNoise2(p * float2(0.017f, 0.011f) + film * 3.2f + slope * 1.5f);
        const float patch = smoothstep(0.50f, 0.78f, film.x * 0.7f + swirl.x * 0.3f);
        const float phase = swirl.y * 2.2f + film.y * 1.5f + grazing * 1.6f + dot(slope, 1.0f) * 1.5f;
        const float3 rainbow = 0.5f + 0.5f * cos(6.2831853f * (phase + float3(0.0f, 0.33f, 0.67f)));
        glow = patch * rainbow * (0.07f + 0.17f * light) * saturate(1.5f - detail.footprint * 0.02f);
    }
    else if (mood == 7) { // Twilight City: black water below the lamps on its walls.
        body = float3(0.004f, 0.006f, 0.024f) + light * float3(0.16f, 0.17f, 0.32f);
        share = 0.80f;
        cover = lerp(alpha.a, 1.0f, 0.60f);
        glow = wr64MoodLamps(wr64Camera.xyz - v * range, n, slope, v);
    }
    else if (mood == 8) { // Southern Island: reef between emerald and blue.
        const float2 reef = wr64FoamNoise2(p * 0.0021f + 3.0f), rough = wr64FoamNoise2(p * 0.0085f + slope * 0.3f);
        const float shallow = smoothstep(0.36f, 0.62f, reef.x * 0.72f + rough.x * 0.28f);
        body = lerp(float3(0.004f, 0.070f, 0.200f) + light * float3(0.16f, 0.36f, 0.55f),
            float3(0.010f, 0.240f, 0.170f) + light * float3(0.30f, 0.74f, 0.52f), shallow);
        share = 0.66f;
        glow = shallow * wr64MoodCaustics(p, v, slope, detail.footprint, 60.0f) * float3(0.34f, 0.52f, 0.32f) +
            crest * facing * float3(0.01f, 0.14f, 0.10f);
    }
    else if (mood == 9) { // Glacier Coast: rock flour and drifting ice.
        body = float3(0.14f, 0.34f, 0.40f) + light * float3(0.42f, 0.58f, 0.60f);
        share = 0.66f;
        cover = lerp(alpha.a, 1.0f, 0.65f);
        const float2 q = p + wr64MoodDrift(1.0f, 60.0f);
        const float field = smoothstep(0.50f, 0.72f, wr64FoamNoise2(q * 0.0040f + 8.0f).x);
        [branch] if (field > 0.0f && detail.footprint < 30.0f) {
            const float2 floe = wr64MoodFloes(q * 0.030f);
            const float edge = 0.10f + 0.03f * detail.footprint;
            const float here = step(1.0f - field * 0.85f, floe.y) * smoothstep(0.08f, 0.08f + edge, floe.x) *
                saturate(2.0f - detail.footprint / 15.0f);
            body = lerp(body, float3(0.80f, 0.91f, 0.97f) * (0.80f + 0.25f * light) * (0.92f + 0.12f * frac(floe.y * 7.0f)), here);
            share = lerp(share, 1.0f, here);
            cover = lerp(cover, 1.0f, here);
        }
    }
    else if (mood == 10) { // The volcanic crater: black water, embers on its waves.
        body = float3(0.016f, 0.012f, 0.014f) + light * float3(0.25f, 0.125f, 0.10f);
        share = 0.76f;
        cover = lerp(alpha.a, 1.0f, 0.62f);
        glow = wr64MoodLamps(wr64Camera.xyz - v * range, n, slope, v) + crest * facing * float3(0.10f, 0.025f, 0.008f);
    }
    else return;
    color.rgb = lerp(color.rgb, body, share) + glow;
    // Added light shows as light, also where the water is nearly clear.
    alpha.a = lerp(cover, 1.0f, saturate(max(glow.r, max(glow.g, glow.b))) * 0.6f);
    [branch] if (mood == 5) {
        // Far water fades into the haze of the shore behind it. Slow, wide banks
        // only vary how early that begins; they never stand out as patches.
        const float2 bank = wr64FoamNoise2(p * float2(0.00045f, 0.0006f) + wr64MoodDrift(1.0f, 0.22f));
        const float mist = smoothstep(700.0f, 6500.0f, range * (0.80f + 0.40f * (bank.x * 0.7f + bank.y * 0.3f))) * 0.62f;
        color.rgb = lerp(color.rgb, float3(0.56f, 0.64f, 0.66f), mist);
        alpha.a = lerp(alpha.a, 1.0f, mist);
    }
    color.rgb = lerp(usual, saturate(color.rgb), saturate(wr64WaterWind.w));
    alpha.a = lerp(usualCover, alpha.a, saturate(wr64WaterWind.w));
}
#endif
