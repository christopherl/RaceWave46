#ifndef WR64_WATER_CURVE_INCLUDED
#define WR64_WATER_CURVE_INCLUDED

#include "Wr64WaterDetail.hlsli"

// Wave Roundness as a curved surface. Every native water triangle becomes a
// cubic height patch over the same ground triangle. Native vertices keep their
// exact height. Each edge depends only on its own two vertices, so neighbouring
// triangles always meet without gaps.
struct Wr64WaterCorner {
    float3 position;
    float2 gradient;  // Smoothed native slope along world x and z.
    bool curved;      // False on the rim of the sheet, which must stay straight.
    float fade;       // Curve strength at this corner's distance.
};

// Curving is invisible far away, where the continued waves add most triangles.
// It depends on the corner alone, so neighbouring triangles keep a shared edge.
#define WR64_WATER_CURVE_FADE_START 900.0f
#define WR64_WATER_CURVE_FADE_END 1300.0f

float wr64WaterCurveFade(float3 position, float3 camera) {
    const float distance = length(position.xz - camera.xz);
    return saturate((WR64_WATER_CURVE_FADE_END - distance) / (WR64_WATER_CURVE_FADE_END - WR64_WATER_CURVE_FADE_START));
}

struct Wr64WaterPatch {
    Wr64WaterCorner corner[3];
    float amount;
};

float2 wr64WaterGradient(float3 normal, out bool valid) {
    if (normal.y < 0.0f) normal = -normal;
    valid = all(isfinite(normal)) && normal.y > 0.05f;
    return valid ? -normal.xz / normal.y : float2(0.0f, 0.0f);
}

// Height of the edge control point next to corner i, on the way to corner j,
// relative to the straight edge.
float wr64WaterEdgeLift(Wr64WaterCorner i, Wr64WaterCorner j) {
    if (!i.curved) return 0.0f;
    return i.fade * (dot(i.gradient, j.position.xz - i.position.xz) - (j.position.y - i.position.y)) / 3.0f;
}

// Curved height minus native flat height at barycentric w.
float wr64WaterCurveLift(Wr64WaterPatch p, float3 w) {
    const float b01 = wr64WaterEdgeLift(p.corner[0], p.corner[1]), b10 = wr64WaterEdgeLift(p.corner[1], p.corner[0]);
    const float b12 = wr64WaterEdgeLift(p.corner[1], p.corner[2]), b21 = wr64WaterEdgeLift(p.corner[2], p.corner[1]);
    const float b20 = wr64WaterEdgeLift(p.corner[2], p.corner[0]), b02 = wr64WaterEdgeLift(p.corner[0], p.corner[2]);
    const float center = (b01 + b10 + b12 + b21 + b20 + b02) * 0.25f;
    return p.amount * (3.0f * (w.x * w.y * (w.x * b01 + w.y * b10) + w.y * w.z * (w.y * b12 + w.z * b21) +
        w.z * w.x * (w.z * b20 + w.x * b02)) + 6.0f * w.x * w.y * w.z * center);
}

// Native glare coordinates store the slope (see Wr64WaterDetail.hlsli).
bool wr64WaterDecodeSlope(float2 uv, out float2 slope) {
    const float2 n = (uv - WR64_WATER_GLARE_CENTER) / WR64_WATER_GLARE_RADIUS;
    const float square = dot(n, n);
    const bool valid = square < 0.98f;
    slope = valid ? -n * rsqrt(max(1.0f - square, 0.02f)) / WR64_WATER_SLOPE_GAIN : float2(0.0f, 0.0f);
    return valid;
}

float2 wr64WaterEncodeSlope(float2 slope) {
    const float2 g = slope * WR64_WATER_SLOPE_GAIN;
    return WR64_WATER_GLARE_CENTER - WR64_WATER_GLARE_RADIUS * g * rsqrt(1.0f + dot(g, g));
}

// Wakes, spray, shadows and craft were placed against the native flat surface.
// Give each curved point the depth at which its own view ray meets that flat
// surface, so all of them are hidden or shown exactly as before. clipZ is
// before the division by w; cameraZ is the clip z of the camera position.
float wr64WaterNativeDepth(float clipZ, float cameraZ, float3 curvedPosition, float3 camera,
    float lift, float2 flatGradient) {
    const float3 ray = curvedPosition - camera;
    const float distance = length(ray);
    if (!(distance > 1.0f)) return clipZ;
    const float3 direction = ray / distance;
    // Near a silhouette the ray grazes or misses the flat surface; keep the
    // correction finite there.
    const float approach = max(dot(direction.xz, flatGradient) - direction.y, 0.06f);
    const float travel = clamp(lift / approach, -0.25f * distance, 96.0f);
    return clipZ + cameraZ * (distance / (distance + travel) - 1.0f);
}

float2 wr64WaterFlatGradient(float3 a, float3 b, float3 c) {
    const float3 n = cross(b - a, c - a);
    return abs(n.y) > 1e-4f ? -n.xz / n.y : float2(0.0f, 0.0f);
}
#endif
