// Experimental water pass: keep native clip/UV/color evaluation and carry the
// matching presentation-time world position through perspective interpolation.
#define DYNAMIC_RENDER_PARAMS
#define VSMain Wr64BaseVSMain
#include "RasterVS.hlsl"
#undef VSMain

ByteAddressBuffer wr64WorldPositions : register(t27, space0);
ByteAddressBuffer wr64WaterAdjacency : register(t68, space0);

cbuffer Wr64ReflectionVertexParams : register(b25, space0) {
    float4 wr64Camera;
    uint wr64DebugView;
    float wr64Strength;
    uint wr64Enabled;
    uint wr64SmoothNormals;
    uint4 wr64OtherParams[231];
    float4 wr64WaterDetailOptions; // z: curve amount.
};

// Smoothed normal, with the signed crest curvature in w. While the surface is
// curved, vertices on the rim of the sheet carry an extra 8 there, which
// Wr64WaterCurveGS removes again.
float4 wr64ReflectionNormal(uint vertexId) {
    if (wr64Enabled == 0 || wr64SmoothNormals == 0) return 0;
    uint2 header = wr64WaterAdjacency.Load2(vertexId * 8);
    float3 normal = 0;
    const float3 center = asfloat(wr64WorldPositions.Load3(vertexId * 16));
    float rise = 0, reach = 0, around = 0;
    // CPU adjacency crosses welded native VTX batches. Geometry is evaluated
    // here from the same presentation positions as the raster and ray scene.
    for (uint i = 0; i < min(header.y, 64u); ++i) {
        uint3 face = wr64WaterAdjacency.Load3(header.x + i * 12);
        float3 a = asfloat(wr64WorldPositions.Load3(face.x * 16));
        float3 b = asfloat(wr64WorldPositions.Load3(face.y * 16));
        float3 c = asfloat(wr64WorldPositions.Load3(face.z * 16));
        float3 area = cross(b - a, c - a);
        // The tagged water is a height field; orient all winding consistently.
        if (area.y < 0) area = -area;
        if (all(isfinite(area))) {
            normal += area;
            // Both other corners of each face; the vertex itself adds zero.
            rise += (center.y - a.y) + (center.y - b.y) + (center.y - c.y);
            const float2 spokes[3] = { a.xz - center.xz, b.xz - center.xz, c.xz - center.xz };
            const float3 spans = float3(length(spokes[0]), length(spokes[1]), length(spokes[2]));
            reach += spans.x + spans.y + spans.z;
            // Angle this face covers around the vertex; a full turn is interior.
            for (uint s = 0; s < 3; ++s) {
                const uint t = (s + 1) % 3;
                if (spans[s] > 1e-3f && spans[t] > 1e-3f)
                    around += acos(clamp(dot(spokes[s], spokes[t]) / (spans[s] * spans[t]), -1.0f, 1.0f));
            }
        }
    }
    float lengthSquared = dot(normal, normal);
    const float rim = wr64WaterDetailOptions.z > 0.0f && around < 6.2f ? 8.0f : 0.0f;
    return lengthSquared > 1e-12f && all(isfinite(normal))
        ? float4(normal * rsqrt(lengthSquared), reach > 1e-3f && isfinite(rise) ? clamp(rise / reach, -4.0f, 4.0f) + rim : rim)
        : float4(0, 0, 0, 0);
}

void VSMain(float4 position : POSITION, float2 uv : TEXCOORD, float4 color : COLOR,
    uint vertexId : SV_VertexID, out float4 clip : SV_POSITION,
    out float2 outUV : TEXCOORD0, out float4 smoothColor : COLOR0,
    out float4 flatColor : COLOR1, out float3 worldPosition : TEXCOORD1,
    out float4 reflectionNormal : TEXCOORD2) {
    RasterVS(getRenderParams(), position, uv, color, clip, outUV, smoothColor, flatColor);
    worldPosition = asfloat(wr64WorldPositions.Load3(vertexId * 16));
    reflectionNormal = wr64ReflectionNormal(vertexId);
}
