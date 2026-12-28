// Direct3D 12 only: subdivide the native water at draw time. Simulation, frame
// interpolation, the vertex buffers and every other pass keep the native sheet.
#include "shared/rt64_raster_params.h"
#include "Wr64WaterCurve.hlsli"

[[vk::push_constant]] ConstantBuffer<RasterParams> gConstants : register(b0, space0);

cbuffer Wr64ReflectionGeometryParams : register(b25, space0) {
    float4 wr64Camera;
    uint4 wr64Options;
    uint4 wr64OtherParams[231];
    float4 wr64WaterDetailOptions; // Detail strength, clock, curve amount, clip z of the camera.
    float4 wr64WaterClipUp;        // Clip space change per unit of world height.
};

// Must match Wr64WaterReflectionVS and every water pixel shader.
struct Wr64WaterVertexData {
    float4 clip : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 smoothColor : COLOR0;
    nointerpolation float4 flatColor : COLOR1;
    float3 worldPosition : TEXCOORD1;
    float4 surfaceNormalCrest : TEXCOORD2;
};

#define WR64_WATER_CURVE_STEPS 4

[maxvertexcount(24)]
void GSMain(triangle Wr64WaterVertexData v[3], inout TriangleStream<Wr64WaterVertexData> stream) {
    const float amount = wr64Options.z != 0 && wr64Options.w != 0 ? saturate(wr64WaterDetailOptions.z) : 0.0f;
    Wr64WaterPatch p;
    p.amount = amount;
    float crest[3];
    float2 slope[3];
    bool curved = amount > 0.0f, slopes = true, anyCurved = false;
    int2 side = int2(0, 0);
    int i;
    for (i = 0; i < 3; ++i) {
        // The vertex shader marks rim vertices with an offset on the crest.
        const bool rim = v[i].surfaceNormalCrest.w > 4.0f;
        crest[i] = v[i].surfaceNormalCrest.w - (rim ? 8.0f : 0.0f);
        bool valid;
        p.corner[i].position = v[i].worldPosition;
        p.corner[i].gradient = wr64WaterGradient(v[i].surfaceNormalCrest.xyz, valid);
        p.corner[i].fade = valid && !rim ? wr64WaterCurveFade(v[i].worldPosition, wr64Camera.xyz) : 0.0f;
        p.corner[i].curved = p.corner[i].fade > 0.0f;
        anyCurved = anyCurved || p.corner[i].curved;
        side += int2(sign(v[i].clip.x) * (abs(v[i].clip.x) > 1.25f * abs(v[i].clip.w)), v[i].clip.w <= 0.0f);
        curved = curved && all(isfinite(v[i].worldPosition)) && all(isfinite(v[i].clip));
        slopes = wr64WaterDecodeSlope(v[i].uv, slope[i]) && slopes;
    }
    // Triangles beside or behind the view need no curve either.
    curved = curved && anyCurved && abs(side.x) < 3 && side.y < 3;
    if (!curved) {
        for (i = 0; i < 3; ++i) {
            Wr64WaterVertexData o = v[i];
            o.surfaceNormalCrest.w = crest[i];
            stream.Append(o);
        }
        return;
    }
    const float2 flatGradient = wr64WaterFlatGradient(v[0].worldPosition, v[1].worldPosition, v[2].worldPosition);
    float4 up = wr64WaterClipUp;
    up.xy = up.xy * gConstants.screenScale + gConstants.screenOffset * up.w;
    for (int row = 0; row < WR64_WATER_CURVE_STEPS; ++row) {
        for (int k = 0; k <= 2 * row + 2; ++k) {
            // Zigzag between grid line row + 1 and grid line row. Integer
            // weights give both sides of an edge the same points, and this order
            // keeps the native winding.
            const int ring = row + 1 - (k & 1);
            const int along = k >> 1;
            const float3 w = float3(WR64_WATER_CURVE_STEPS - ring, along, ring - along) / float(WR64_WATER_CURVE_STEPS);
            Wr64WaterVertexData o;
            const float lift = wr64WaterCurveLift(p, w);
            o.clip = v[0].clip * w.x + v[1].clip * w.y + v[2].clip * w.z + up * lift;
            o.worldPosition = v[0].worldPosition * w.x + v[1].worldPosition * w.y + v[2].worldPosition * w.z;
            o.worldPosition.y += lift;
            o.clip.z = wr64WaterNativeDepth(o.clip.z, wr64WaterDetailOptions.w, o.worldPosition, wr64Camera.xyz,
                lift, flatGradient);
            // Light follows the smooth slope between the native vertices, not the
            // curve itself, whose bends would show as ridges in the glints.
            o.uv = slopes ? wr64WaterEncodeSlope(slope[0] * w.x + slope[1] * w.y + slope[2] * w.z)
                : v[0].uv * w.x + v[1].uv * w.y + v[2].uv * w.z;
            o.smoothColor = v[0].smoothColor * w.x + v[1].smoothColor * w.y + v[2].smoothColor * w.z;
            o.flatColor = v[0].flatColor;
            o.surfaceNormalCrest = float4(v[0].surfaceNormalCrest.xyz * w.x + v[1].surfaceNormalCrest.xyz * w.y +
                v[2].surfaceNormalCrest.xyz * w.z, crest[0] * w.x + crest[1] * w.y + crest[2] * w.z);
            stream.Append(o);
        }
        stream.RestartStrip();
    }
}
