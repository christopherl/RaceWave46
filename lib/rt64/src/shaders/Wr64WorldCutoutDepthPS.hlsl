// Depth ahead of Wr64RasterShadowWorldPS for scenery with holes, such as leaves.
// The native test decides, so both leave out the same pixels.
#define DYNAMIC_RENDER_PARAMS
#define PSMain Wr64WorldBasePSMain
#include "RasterPS.hlsl"
#undef PSMain

void PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0,
    float4 smoothColor : COLOR0, nointerpolation float4 flatColor : COLOR1,
    float3 worldPosition : TEXCOORD1, bool frontFace : SV_IsFrontFace) {
    float4 color, alpha;
    if (!RasterPS(getRenderParams(), position, uv, smoothColor, flatColor, frontFace, color, alpha)) discard;
}
