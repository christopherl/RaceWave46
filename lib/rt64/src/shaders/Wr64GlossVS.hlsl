// The game's own draw once more, with the normal and the place in the world.
#define DYNAMIC_RENDER_PARAMS
#define VSMain Wr64BaseVSMain
#include "RasterVS.hlsl"
#undef VSMain

ByteAddressBuffer wr64WorldPositions : register(t27, space0);
ByteAddressBuffer wr64WorldNormals : register(t28, space0);

void VSMain(float4 position : POSITION, float2 uv : TEXCOORD, float4 color : COLOR,
    uint vertexId : SV_VertexID, out float4 clip : SV_POSITION, out float2 outUV : TEXCOORD0,
    out float3 place : TEXCOORD1, out float3 normal : TEXCOORD2, nointerpolation out uint cull : TEXCOORD3) {
    const RenderParams rp = getRenderParams();
    float4 smoothColor, flatColor;
    RasterVS(rp, position, uv, color, clip, outUV, smoothColor, flatColor);
    clip.z -= 2.0e-6f * clip.w; // Lies on the surface it covers.
    place = asfloat(wr64WorldPositions.Load3(vertexId * 16));
    normal = asfloat(wr64WorldNormals.Load3(vertexId * 16));
    cull = renderFlagCulling(rp.flags) ? 1 : 0;
}
