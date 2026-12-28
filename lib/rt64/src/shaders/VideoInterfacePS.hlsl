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

float4 PSMain(in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET {
#if !defined(WR64_BOOT_LOGO)
    [branch] if (gConstants.wr64LensStrength > 0.0f) {
        const float4 lens = wr64Lens(uv);
        if (lens.z > 0.0f || any(lens.xy != 0.0f)) {
            const float2 bent = clamp(uv + lens.xy, 0.001f, 0.999f);
            const float4 behind = SampleInput(((gConstants.sourceUVOffset + bent * gConstants.sourceUVScale) / gConstants.textureResolution) * gConstants.videoResolution);
            const float3 drop = saturate(behind.rgb * (1.0f + lens.w) + max(lens.w, 0.0f) * 0.45f);
            return float4(lens.z > 0.0f ? lerp(SampleInput(((gConstants.sourceUVOffset + uv * gConstants.sourceUVScale) / gConstants.textureResolution) * gConstants.videoResolution).rgb, drop, lens.z) : behind.rgb, 1.0f);
        }
    }
#endif
    return wr64Picture(uv);
}
