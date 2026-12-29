#ifndef WR64_PICTURE_LOOK_INCLUDED
#define WR64_PICTURE_LOOK_INCLUDED
Texture2D<float4> gGlow : register(t3);

float3 wr64PictureLook(float2 uv, float3 color) {
    [branch] if (gConstants.wr64Glow > 0.0f) {
        const float2 at = clamp(gConstants.sourceUVOffset + uv * gConstants.sourceUVScale, 0.001f, 0.999f);
        const float3 glow = saturate(gGlow.SampleLevel(gSampler, at, 0).rgb * gConstants.wr64Glow);
        color = 1.0f - (1.0f - color) * (1.0f - glow);
    }
    [branch] if (gConstants.wr64Grade > 0.0f) {
        const float level = dot(color, float3(0.30f, 0.59f, 0.11f));
        float3 graded = max(lerp(level.xxx, color, gConstants.wr64Saturation), 0.0f);
        graded *= lerp(float3(gConstants.wr64DarkR, gConstants.wr64DarkG, gConstants.wr64DarkB),
            float3(gConstants.wr64BrightR, gConstants.wr64BrightG, gConstants.wr64BrightB), smoothstep(0.1f, 0.8f, level));
        graded = saturate(graded);
        graded = lerp(graded, graded * graded * (3.0f - 2.0f * graded), gConstants.wr64Contrast);
        color = lerp(color, graded, gConstants.wr64Grade);
    }
    return color;
}
#endif
