#define DYNAMIC_RENDER_PARAMS
#define PSMain Wr64ShadowUnusedPSMain
#include "RasterPS.hlsl"
#undef PSMain
#include "Wr64WaterParams.hlsli"
#include "Wr64RasterShadow.hlsli"

void PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0,
    float4 smoothColor : COLOR0, nointerpolation float4 flatColor : COLOR1,
    float3 worldPosition : TEXCOORD1, float4 surfaceNormalCrest : TEXCOORD2,
    bool frontFace : SV_IsFrontFace,
    WR64_RT_COLOR_OUTPUT out float4 pixelColor : SV_TARGET0,
    WR64_RT_ALPHA_OUTPUT out float4 pixelAlpha : SV_TARGET1) {
    const Wr64WaterDetail detail = wr64WaterDetail(worldPosition, surfaceNormalCrest.w);
    if (wr64WaterCovered(position, worldPosition)) discard;
    const float3 shadowReceiverNormal = cross(ddx(worldPosition), ddy(worldPosition));
    if (!RasterPS(getRenderParams(), position, wr64WaterDetailTexcoord(detail, uv), smoothColor, flatColor,
        frontFace, pixelColor, pixelAlpha)) discard;
    wr64WaterDetailShade(detail, pixelColor, pixelAlpha);
    wr64WaterEffects(position, detail, worldPosition, surfaceNormalCrest.xyz, pixelColor, pixelAlpha);
    wr64ApplyRasterShadowNativeWater(wr64RasterWaterShadowTransmission(worldPosition, shadowReceiverNormal),
        pixelColor, pixelAlpha);
    pixelAlpha.a *= wr64WaterEdge(position, worldPosition);
}
