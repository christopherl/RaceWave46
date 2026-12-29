//
// RT64
//

#include "shared/rt64_video_interface.h"

[[vk::push_constant]] ConstantBuffer<VideoInterfaceCB> gConstants : register(b0);
Texture2D<float4> gInput : register(t1);
SamplerState gSampler : register(s2);

// Limit texture sampling to the area the VI can sample of the texture.

float4 SampleInput(float2 uv) {
    const float2 LowerRight = gConstants.videoResolution / gConstants.textureResolution;
    const float2 HalfPixel = float2(0.5f, 0.5f) / gConstants.textureResolution;
    float2 outsideBorder = step(LowerRight, uv);
    float4 sampledColor = gInput.SampleLevel(gSampler, clamp(uv, HalfPixel, LowerRight - HalfPixel), 0);
    float4 gammaCorrectedColor = pow(sampledColor, gConstants.gamma);
    gammaCorrectedColor.rgb *= max(1.0f - outsideBorder.x - outsideBorder.y, 0.0f);
    gammaCorrectedColor.a = 1.0f;
    return gammaCorrectedColor;
}

//
// Sourced from https://www.shadertoy.com/view/csX3RH
//
float4 PixelAntialiasing(float2 uv) {
    float2 uvTexspace = uv * gConstants.videoResolution;
    float2 seam = floor(uvTexspace + 0.5f);
    uvTexspace = (uvTexspace - seam) / fwidth(uvTexspace) + seam;
    uvTexspace = clamp(uvTexspace, seam - 0.5f, seam + 0.5f);
    return SampleInput(uvTexspace / gConstants.textureResolution);
}

#if defined(WR64_FXAA)
#include "Wr64Fxaa.hlsli"
#elif defined(WR64_BOOT_LOGO)
#include "Wr64BootLogo.hlsli"
#endif

#if !defined(WR64_BOOT_LOGO)
#include "Wr64Lens.hlsli"
#include "Wr64PictureLook.hlsli"
#endif

float4 wr64Picture(float2 uv) {
    const float2 sourceUV = gConstants.sourceUVOffset + uv * gConstants.sourceUVScale;
#if defined(WR64_FXAA)
    return wr64Fxaa((sourceUV / gConstants.textureResolution) * gConstants.videoResolution);
#elif defined(WR64_BOOT_LOGO)
    return wr64BootLogo(sourceUV * gConstants.videoResolution);
#elif defined(PIXEL_ANTIALIASING)
    return PixelAntialiasing(sourceUV);
#else
    return SampleInput((sourceUV / gConstants.textureResolution) * gConstants.videoResolution);
#endif
}

#if !defined(WR64_BOOT_LOGO)
float4 wr64Plain(float2 uv) {
    return SampleInput(((gConstants.sourceUVOffset + uv * gConstants.sourceUVScale) / gConstants.textureResolution) * gConstants.videoResolution);
}

float4 wr64WetPicture(float2 uv) {
    const float4 lens = wr64Lens(uv);
    if (lens.z <= 0.0f && all(lens.xy == 0.0f)) return wr64Picture(uv);
    const float4 behind = wr64Plain(clamp(uv + lens.xy, 0.001f, 0.999f));
    if (lens.z <= 0.0f) return float4(behind.rgb, 1.0f);
    const float3 drop = saturate(behind.rgb * (1.0f + lens.w) + max(lens.w, 0.0f) * 0.45f);
    return float4(lerp(wr64Plain(uv).rgb, drop, lens.z), 1.0f);
}
#endif

float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
#if defined(WR64_BOOT_LOGO)
    return wr64Picture(uv);
#else
    float4 color;
    [branch] if (gConstants.wr64LensStrength > 0.0f || gConstants.wr64RainLens > 0.0f) color = wr64WetPicture(uv);
    else color = wr64Picture(uv);
    [branch] if (gConstants.wr64RainAir > 0.0f) color.rgb = saturate(wr64RainFall(uv, color.rgb));
    [branch] if (gConstants.wr64Flash > 0.0f) {
        // Dark places gain the most, so displays keep their colors.
        const float flash = gConstants.wr64Flash;
        const float dark = saturate(1.0f - max(color.r, max(color.g, color.b)));
        color.rgb = saturate(color.rgb * (1.0f + flash * dark * float3(2.3f, 2.6f, 3.0f)) + flash * dark * float3(0.035f, 0.045f, 0.065f));
    }
    color.rgb = wr64PictureLook(uv, saturate(color.rgb));
    return color;
#endif
}
