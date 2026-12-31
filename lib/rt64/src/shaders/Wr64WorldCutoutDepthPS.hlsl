// Depth ahead of Wr64RasterShadowWorldPS for scenery with holes, such as leaves.
// The native test decides, so both leave out the same pixels.
#ifdef LIBRARY // Linked with the values of one material, see rt64_wr64_special_shader.h.
#define WR64_SURFACE
#else
#define DYNAMIC_RENDER_PARAMS
#endif
#define PSMain Wr64WorldBasePSMain
#include "RasterPS.hlsl"
#undef PSMain
#ifdef LIBRARY
RenderParams getRenderParams();
#endif

LIBRARY_EXPORT void Wr64Surface(float4 position, float2 uv, float4 smoothColor, float4 flatColor, float3 worldPosition, bool frontFace) {
    float4 color, alpha;
    if (!RasterPS(getRenderParams(), position, uv, smoothColor, flatColor, frontFace, color, alpha)) discard;
}

#ifndef LIBRARY
void PSMain(float4 position : SV_POSITION, float2 uv : TEXCOORD0,
    float4 smoothColor : COLOR0, nointerpolation float4 flatColor : COLOR1,
    float3 worldPosition : TEXCOORD1, bool frontFace : SV_IsFrontFace) {
    Wr64Surface(position, uv, smoothColor, flatColor, worldPosition, frontFace);
}
#endif
