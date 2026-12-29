// Land at the water's edge: soaked by the waves, with a thin sheet of water that
// runs up, leaves a line of foam and drains again. Works on the height above the
// calm water, so it needs no depth and no further pass.
#ifndef WR64_SHORELINE_INCLUDED
#define WR64_SHORELINE_INCLUDED

// Color without fog. The normal faces the viewer.
float3 wr64ShorelineColor(float3 color, float3 position, float3 normal, float3 toEye, float open, float footprint) {
    const float2 p = position.xz;
    const float height = position.y - wr64Shore.x;
    // The same wave climbs higher on a wall than on level sand.
    const float level = smoothstep(0.55f, 0.95f, normal.y);
    const float reach = wr64Shore.y * lerp(1.6f, 1.0f, level);
    [branch] if (height > reach * 2.0f || height < -reach) return color;
    const float2 broad = wr64FoamNoise2(p * 0.013f + 4.0f), fine = wr64FoamNoise2(p * 0.071f + 11.0f);
    const float uneven = (broad.x - 0.5f) * 0.7f + (fine.x - 0.5f) * 0.25f;
    const float at = height / reach + uneven;
    // Under water the ground keeps its own color.
    const float wet = (1.0f - smoothstep(0.75f, 1.35f, at)) * smoothstep(-0.7f, 0.0f, height / reach);
    const float lap = wr64ShoreLap(p, wr64WaterDetailOptions.y);
    const float front = lerp(0.05f, 0.85f, lap);
    const float sheet = (1.0f - smoothstep(front - 0.04f, front + 0.02f, at)) * wet;
    // Wet ground is darker and richer, not greyer.
    const float light = dot(color, float3(0.299f, 0.587f, 0.114f));
    const float3 soaked = max(lerp(light.xxx, color, 1.25f), 0.0f) * (1.0f - wr64Shore.z);
    color = lerp(color, soaked, saturate(wet * (0.8f + 0.2f * sheet)));
    // It mirrors the sky, most of all while water still stands on it.
    const float3 halfway = normalize(wr64ShadowMapLight.xyz + toEye);
    const float grazing = pow(1.0f - saturate(dot(normal, toEye)), 4.0f);
    const float gloss = wet * lerp(0.25f, 1.0f, sheet) * lerp(0.35f, 1.0f, level);
    color += gloss * (grazing * 0.42f * wr64CourseShade.rgb * float3(0.80f, 0.92f, 1.0f) +
        open * 0.30f * pow(saturate(dot(normal, halfway)), 60.0f) * wr64CourseSun.rgb) * saturate(0.35f + light);
    // Foam at the front, thinner and torn where the water drains.
    const float near = saturate(1.6f - footprint * 0.22f);
    const float2 walls = abs(wr64FoamNoise2(p * 0.11f + broad * 2.0f) * 2.0f - 1.0f);
    const float lace = lerp(0.6f, 1.0f - 0.5f * (walls.x + walls.y), near);
    const float edge = smoothstep(front - 0.42f, front - 0.03f, at) * (1.0f - smoothstep(front - 0.01f, front + 0.05f, at));
    const float foam = smoothstep(0.75f - 0.75f * edge, 1.05f - 0.60f * edge, lace) * saturate(edge * 2.0f) * wet * wr64Shore.w;
    return lerp(color, saturate(light * 0.9f + 0.42f) * float3(1.0f, 0.99f, 0.96f), saturate(foam) * 0.88f);
}
#endif
