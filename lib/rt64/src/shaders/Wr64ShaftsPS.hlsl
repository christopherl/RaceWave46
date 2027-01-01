// Light shafts. Sunlight falls through gaps in the clouds, is cut by whatever
// throws a shadow, and shows most toward the sun. The air between the shafts
// stays clear: nothing is veiled. Drawn over the course, before the display.
#include "FbRendererCommon.hlsli"
#include "Wr64VolumeClouds.hlsli"
#include "Wr64RasterShadow.hlsli"

#if defined(MULTISAMPLING)
Texture2DMS<float> gBackgroundDepth : register(t2, space3);
float sceneDepth(int2 pixel) { return gBackgroundDepth.Load(pixel, 0); }
#else
Texture2D<float> gBackgroundDepth : register(t2, space3);
float sceneDepth(int2 pixel) { return gBackgroundDepth.Load(int3(pixel, 0)); }
#endif

#define SHAFT_REACH 6500.0f
#define SHAFT_STEPS 10

float shaftHash(int2 p) {
    uint n = (uint(p.x) * 0x9E3779B1u) ^ (uint(p.y) * 0x85EBCA77u);
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return float((n ^ (n >> 15)) & 0xFFFFu) / 65535.0f;
}

float shaftNoise(float2 p) {
    const float2 cell = floor(p), f = p - cell, s = f * f * (3.0f - 2.0f * f);
    const int2 c = int2(cell);
    return lerp(lerp(shaftHash(c), shaftHash(c + int2(1, 0)), s.x), lerp(shaftHash(c + int2(0, 1)), shaftHash(c + 1), s.x), s.y);
}

// Lit by the sun, or in the shadow of something.
float shaftOpen(float3 p) {
    const float4 clip = wr64ShadowMapClip(p);
    const float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
    if (any(uv <= 0.0f) || any(uv >= 1.0f) || clip.z <= 0.0f || clip.z >= 1.0f) return 1.0f;
    return wr64ShadowMap.SampleLevel(gNearestClampClampSampler, uv, 0) < clip.z - 0.0006f ? 0.0f : 1.0f;
}

// Sparks and flakes of soot above the lagoon of the volcano. They live in the
// world on upright sheets, so that they pass by and vanish behind the rocks.
// Color to add in rgb, what they hide in a.
float4 shaftSparks(float3 eye, float3 way, float far, float time, float fury, float pixel) {
    float4 sum = 0.0f;
    [unroll] for (int axis = 0; axis < 2; ++axis) {
        // Sheets across the view; the other set fades in before these are seen from the side.
        const float into = axis ? way.z : way.x, from = axis ? eye.z : eye.x;
        const float share = smoothstep(0.45f, 0.75f, abs(into));
        [branch] if (share <= 0.0f) continue;
        const float gap = 190.0f, step_ = into > 0.0f ? 1.0f : -1.0f;
        const float first = into > 0.0f ? floor(from / gap) + 1.0f : ceil(from / gap) - 1.0f;
        [loop] for (int i = 0; i < 9; ++i) {
            const float sheet = first + step_ * i, along = (sheet * gap - from) / into;
            if (along >= far) break;
            const float3 at = eye + way * along;
            const float grain = pixel * along;
            const float seen = share * smoothstep(50.0f, 160.0f, along) * (1.0f - smoothstep(1300.0f, 1850.0f, along));
            // Closer to the volcano there are more.
            const float close = 1.0f - smoothstep(2800.0f, 5600.0f, length(at.xz));
            const int layer = int(sheet) * 31 + axis * 977;
            { // Sparks on one sheet, soot on the next.
                const int soot = int(sheet) & 1;
                const float size = soot ? 120.0f : 95.0f;
                const float drift = time * (soot ? 34.0f : 58.0f);
                const float across = ((axis ? at.x : at.z) + drift) / size + soot * 0.37f;
                const int column = int(floor(across));
                const float pace = shaftHash(int2(column, layer + 5 + soot));
                const float up = (at.y - time * (soot ? -lerp(14.0f, 34.0f, pace) : lerp(55.0f, 130.0f, pace))) / size + pace * 17.0f;
                const int row = int(floor(up));
                const float2 h = float2(shaftHash(int2(column * 3 + 1, row + layer * 7 + soot * 311)), shaftHash(int2(column * 5 + 2, row * 3 + layer + soot * 173)));
                const float chance = (soot ? 0.20f : 0.17f) * fury * (0.45f + 0.75f * close);
                if (h.x >= chance) continue;
                const float kind = h.x / chance; // Another number of its own.
                const float2 wobble = float2(sin(time * (1.7f + 2.0f * h.y) + 40.0f * h.y), cos(time * (1.3f + 1.6f * kind) + 40.0f * kind)) * 0.10f;
                const float2 q = (float2(frac(across), frac(up)) - (0.25f + 0.5f * float2(h.y, kind)) - wobble) * size;
                if (soot) {
                    const float turn = sin(time * (2.0f + 3.0f * kind) + 30.0f * h.y);
                    const float wide = max(lerp(1.6f, 3.6f, h.y), grain * 0.8f), flat_ = max(wide * (0.35f + 0.65f * abs(turn)), grain * 0.7f);
                    sum.a += seen * 0.75f * exp(-(q.x * q.x / (wide * wide) + q.y * q.y / (flat_ * flat_)));
                } else {
                    const float wide = lerp(0.9f, 2.0f, h.y), drawn = max(wide, grain * 0.75f);
                    const float flicker = 0.55f + 0.45f * sin(time * (9.0f + 14.0f * kind) + 60.0f * h.y);
                    // They cool on their way up.
                    const float heat = flicker * (1.0f - 0.7f * saturate(at.y / 900.0f)) * (wide * wide) / (drawn * drawn);
                    const float d = dot(q * float2(1.0f, 0.75f), q * float2(1.0f, 0.75f)) / (drawn * drawn);
                    sum.rgb += seen * heat * (exp(-d) * float3(1.7f, 0.80f, 0.28f) + exp(-d / 14.0f) * float3(0.34f, 0.085f, 0.015f));
                }
            }
        }
    }
    return float4(sum.rgb, min(sum.a, 0.85f));
}

// Steam where lava runs into the water: a column that billows up, leans with
// the wind and thins out. Its foot glows. Color to add in rgb, what it hides in a.
float4 shaftSteam(float3 eye, float3 way, float far, float time, float grain) {
    float4 sum = 0.0f;
    const float2 flat_ = way.xz;
    const float run = max(dot(flat_, flat_), 1e-3f);
    const float2 right = float2(-flat_.y, flat_.x) / sqrt(run);
    [loop] for (int i = 0; i < 8; ++i) {
        const float4 steam = FbParams.wr64Steam[i];
        if (steam.w <= 0.0f) continue;
        const float2 to = steam.xz - eye.xz;
        const float middle = dot(to, flat_) / run;
        if (middle < 90.0f || middle > far + 60.0f) continue;
        // No farther aside than it is wide at this height, leaning and all.
        const float high = eye.y + way.y * middle - steam.y;
        if (high < -60.0f || high > 640.0f || abs(dot(to, right)) > 170.0f + 0.74f * max(high + 40.0f, 0.0f)) continue;
        const float seed = frac(steam.x * 0.0137f + steam.z * 0.0071f) * 50.0f;
        [unroll] for (int k = 0; k < 3; ++k) {
            const float along = middle + (k - 2 + grain * 0.8f) * 50.0f; // On this side of the rock.
            const float soft = saturate((far - along) / 40.0f) * smoothstep(90.0f, 320.0f, along);
            if (soft <= 0.0f) continue;
            const float3 at = eye + way * along;
            const float h = at.y - steam.y;
            const float side = dot(at.xz - steam.xz, right) - 0.16f * max(h, 0.0f) * sin(seed + time * 0.23f) - 10.0f * sin(h * 0.012f - time * 0.9f + seed);
            const float wide = 84.0f + 0.30f * max(h, 0.0f), u = side / wide;
            if (abs(u) > 1.6f || h < -8.0f || h > 560.0f) continue;
            // It rises, slower the higher it is, and widens; so do its billows.
            const float rise = 130.0f * pow(max(h, 0.0f) / 130.0f, 0.72f) - time * 105.0f;
            const float2 p = float2(u * 1.25f + seed + k * 7.3f, rise / 88.0f);
            const float bend = shaftNoise(p * 0.8f + 17.0f) - 0.5f;
            const float n = 0.56f * shaftNoise(p + bend * 0.9f) + 0.29f * shaftNoise(p * 2.1f + float2(bend, -time * 0.15f) + 31.0f) + 0.15f * shaftNoise(p * 4.3f + 57.0f);
            const float body = exp(-u * u * 1.5f) * smoothstep(-8.0f, 14.0f, h) * (1.0f - smoothstep(200.0f, 560.0f, h));
            const float thick = steam.w * soft * saturate((n - 0.66f + 0.52f * body) * 2.8f) * saturate(body * 2.2f);
            const float a = min(thick * 0.55f, 0.85f);
            // Light from above on its crests, from the lava below on its foot.
            const float3 color = lerp(float3(0.27f, 0.20f, 0.185f), float3(0.66f, 0.54f, 0.50f), saturate(n * 1.5f - 0.25f)) + float3(0.95f, 0.30f, 0.06f) * 0.62f * exp(-max(h, 0.0f) / 62.0f);
            sum.rgb += (1.0f - sum.a) * a * color;
            sum.a += (1.0f - sum.a) * a;
        }
    }
    return sum;
}

float4 PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET0 {
    const float3 way = wr64VolumeView(position.xy), sun = FbParams.wr64ShaftSun.xyz, eye = FbParams.wr64ShaftEye.xyz;
    const float toward = dot(way, sun);
    const float under = sceneDepth(int2(position.xy)) - FbParams.wr64ShaftDepth.y;
    float far = abs(under) > 1e-9f ? FbParams.wr64ShaftDepth.x / under : SHAFT_REACH;
    // Along the camera's axis. Clear water writes no depth; its surface ends the view.
    far = far > 0.0f ? min(far / max(dot(way, normalize(FbParams.wr64CloudForward.xyz)), 0.1f), SHAFT_REACH) : SHAFT_REACH;
    const float above = max(eye.y - FbParams.wr64ShaftDepth.z, 5.0f);
    if (way.y < -1e-4f) far = min(far, above / -way.y);
    [branch] if (FbParams.wr64ShaftLight.w > 0.0f) {
        const float4 sparks = shaftSparks(eye, way, far, FbParams.wr64ShaftDepth.w, FbParams.wr64ShaftLight.w, 2.0f * length(FbParams.wr64CloudUp.xyz) / max(FbParams.resolution.y * FbParams.resolutionScale.y, 1.0f));
        const float4 steam = shaftSteam(eye, way, far, FbParams.wr64ShaftDepth.w, frac(52.9829189f * frac(dot(floor(position.xy), float2(0.06711056f, 0.00583715f)))));
        if (max(max(sparks.r, sparks.a), steam.a) < 0.01f) discard;
        // Soot hides what is behind it; sparks shine over both.
        const float hidden = max(sparks.a, min(sparks.r * 0.5f, 0.6f));
        return float4(steam.rgb * (1.0f - hidden) + sparks.rgb + sparks.a * float3(0.020f, 0.012f, 0.012f), 1.0f - (1.0f - hidden) * (1.0f - steam.a));
    }
    float bright = FbParams.wr64ShaftEye.w * pow(saturate(0.5f + 0.5f * toward), 3.0f);
    if (bright < 0.01f) discard;

    // The clouds are far away, so their gaps stand around the sun like a fan and
    // stay where they are while the craft moves. Two fans drift past each other.
    const float3 side = normalize(cross(float3(0, 1, 0), sun)), top = cross(sun, side);
    const float2 across = float2(dot(way, side), dot(way, top));
    const float away = length(across);
    const float2 round = across / max(away, 1e-4f) * FbParams.wr64ShaftSun.w;
    const float time = FbParams.wr64ShaftDepth.w;
    const float broad = shaftNoise(round + float2(time * 0.045f, 7.0f)), fine = shaftNoise(round * 2.6f + float2(41.0f, time * -0.07f));
    // Close to the sun they run into one another.
    const float fan = smoothstep(0.50f, 0.80f, broad * 0.62f + fine * 0.38f) * smoothstep(0.05f, 0.30f, away);
    bright *= fan;
    if (bright < 0.004f) discard;

    // How much of the way is lit. Interleaved, so that neighbors average out
    // what few steps miss.
    const float grain = frac(52.9829189f * frac(dot(floor(position.xy), float2(0.06711056f, 0.00583715f))));
    float sum = 0.0f, last = 0.0f;
    [loop] for (uint i = 0; i < SHAFT_STEPS; ++i) {
        const float next = far * pow((i + 1.0f) / SHAFT_STEPS, 1.5f);
        const float along = lerp(last, next, grain);
        sum += shaftOpen(eye + way * along) * exp(-along / 2600.0f) * (next - last);
        last = next;
    }
    // Over the light that is there, so bright places stay below white.
    const float shine = min(bright * (1.0f - exp(-sum / 700.0f)), 0.5f);
    return float4(FbParams.wr64ShaftLight.rgb * shine + (grain - 0.5f) / 255.0f, shine);
}
