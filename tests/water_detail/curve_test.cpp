// Runs the production geometry shader on a native style water sheet.
#include "common/rt64_wr64_water_detail.h"
#include "hlsl++.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <vector>

using namespace hlslpp;
static float scalar_saturate(float v) { return std::clamp(v, 0.0f, 1.0f); }
static float scalar_clamp(float v, float a, float b) { return std::clamp(v, a, b); }
static float scalar_rsqrt(float v) { return 1.0f / std::sqrt(v); }
static float scalar_max(float a, float b) { return std::max(a, b); }
static float scalar_abs(float v) { return std::fabs(v); }
static bool allFinite(const float3 &v) { return std::isfinite(float(v.x)) && std::isfinite(float(v.y)) && std::isfinite(float(v.z)); }
static bool allFinite(const float4 &v) { return allFinite(float3(v.xyz)) && std::isfinite(float(v.w)); }
// Shader constants.
struct { float2 screenScale{1.0f, 1.0f}, screenOffset{0.0f, 0.0f}; } gConstants;
static float4 wr64Camera, wr64WaterDetailOptions, wr64WaterClipUp;
static struct { unsigned z = 1, w = 1; } wr64Options;
#define all(X) allFiniteTag(X)
#define isfinite(X) X
static bool allFiniteTag(const float3 &v) { return allFinite(v); }
static bool allFiniteTag(const float4 &v) { return allFinite(v); }
#include "curve_shader.inl"
#undef all
#undef isfinite

static void require(bool good, const char *reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); } }

struct Mat { double m[4][4]; };
static void apply(const Mat &m, const double v[4], double o[4]) { for (int r = 0; r < 4; ++r) { o[r] = 0; for (int c = 0; c < 4; ++c) o[r] += m.m[r][c] * v[c]; } }

int main() {
    constexpr int R = 10;
    std::mt19937 random(7);
    std::uniform_real_distribution<float> noise(-28.0f, 28.0f);
    std::map<std::pair<int, int>, float> height;
    const auto inside = [&](int q, int r) { return std::abs(q) <= R && std::abs(r) <= R && std::abs(q - r) <= R; };
    for (int r = -R; r <= R; ++r) for (int q = -R; q <= R; ++q) if (inside(q, r))
        height[{q, r}] = std::floor(24.0f * std::sin(q * 0.8f + r * 0.5f) + noise(random));
    // Camera looking down a little, as the race camera does.
    const double eye[3] = {20, 170, -520}, pitch = -0.25, focal = 1.7, zn = 20, zf = 12000;
    const double c = std::cos(pitch), s = std::sin(pitch);
    Mat vp = {{{-focal, 0, 0, 0}, {0, focal * 1.33 * c, -focal * 1.33 * s, 0},
        {0, zf / (zf - zn) * s, zf / (zf - zn) * c, 0}, {0, s, c, 0}}};
    for (int r = 0; r < 4; ++r) vp.m[r][3] = -(vp.m[r][0] * eye[0] + vp.m[r][1] * eye[1] + vp.m[r][2] * eye[2]) - (r == 2 ? zn * zf / (zf - zn) : 0);
    const double scale[3] = {212, 120, 0.5}, translate[3] = {212, 120, 0.5}, resolution[2] = {424, 240};
    float column[16];
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k) column[k * 4 + r] = float(vp.m[r][k]);
    const auto clipInfo = RT64::wr64WaterClip(column, {20, 170, -520}, {212, 120, 0.5f}, {212, 120, 0.5f}, {424, 240});
    require(clipInfo.valid, "projection accepted");
    gConstants.screenScale = float2(0.8f, 0.9f); gConstants.screenOffset = float2(0.1f, -0.05f);
    // The path native vertices take: RSPProcessCS, viewport, RasterVS.
    const auto project = [&](double x, double y, double z) {
        const double in[4] = {x, y, z, 1}; double t[4]; apply(vp, in, t);
        const double sx = t[0] / t[3] * scale[0] + translate[0], sy = -t[1] / t[3] * scale[1] + translate[1], sz = t[2] / t[3] * scale[2] + translate[2];
        const double nx = (sx - resolution[0] / 2) / (resolution[0] / 2) * t[3], ny = (sy - resolution[1] / 2) / (-resolution[1] / 2) * t[3];
        return std::array<double, 4>{nx * 0.8 + 0.1 * t[3], ny * 0.9 - 0.05 * t[3], sz * t[3], t[3]};
    };
    wr64Camera = float4(20.0f, 170.0f, -520.0f, 1.0f);
    wr64WaterClipUp = float4(clipInfo.up[0], clipInfo.up[1], clipInfo.up[2], clipInfo.up[3]);
    const auto position = [&](int q, int r) { return std::array<double, 3>{(q - r / 2.0) * 64.0, height.at({q, r}), r * 55.4256}; };
    const auto vertex = [&](int q, int r) {
        const auto p = position(q, r);
        // Same least squares slope as the adjacency normals of a full fan.
        const auto h = [&](int dq, int dr) { const auto it = height.find({q + dq, r + dr}); return it == height.end() ? p[1] : double(it->second); };
        const double dx = (2 * (h(1, 0) - h(-1, 0)) + (h(1, 1) - h(-1, -1)) - (h(0, 1) - h(0, -1))) / 6 / 64;
        const double dz = ((h(1, 1) - h(-1, -1)) + (h(0, 1) - h(0, -1))) / 4 / 55.4256;
        const double l = std::sqrt(1 + dx * dx + dz * dz);
        const bool rim = !(inside(q + 1, r) && inside(q - 1, r) && inside(q, r + 1) && inside(q, r - 1) && inside(q + 1, r + 1) && inside(q - 1, r - 1));
        const auto k = project(p[0], p[1], p[2]);
        Wr64WaterVertexData v;
        v.clip = float4(float(k[0]), float(k[1]), float(k[2]), float(k[3]));
        v.uv = wr64WaterEncodeSlope(float2(float(dx), float(dz)));
        v.smoothColor = v.flatColor = float4(1.0f, 0.5f, 0.25f, 1.0f);
        v.worldPosition = float3(float(p[0]), float(p[1]), float(p[2]));
        v.surfaceNormalCrest = float4(float(-dx / l), float(1 / l), float(-dz / l), 0.1f + (rim ? 8.0f : 0.0f));
        return v;
    };
    using Key = std::array<float, 3>;
    int skipped = 0, subdivided = 0;
    double largestLift = 0, worstClip = 0, worstDepth = 0, worstUv = 0; int triangles = 0, depthChecks = 0;
    for (float amount : {0.0f, 0.5f, 1.0f}) {
        wr64WaterDetailOptions = float4(0.0f, 0.0f, amount, clipInfo.cameraZ);
        std::map<std::pair<Key, Key>, int> edges;
        for (int r = -R; r < R; ++r) for (int q = -R; q < R; ++q) for (int half = 0; half < 2; ++half) {
            const std::pair<int, int> n[3] = {{q, r}, half ? std::pair<int, int>{q + 1, r + 1} : std::pair<int, int>{q + 1, r}, half ? std::pair<int, int>{q, r + 1} : std::pair<int, int>{q + 1, r + 1}};
            if (!inside(n[0].first, n[0].second) || !inside(n[1].first, n[1].second) || !inside(n[2].first, n[2].second)) continue;
            Wr64WaterVertexData v[3] = {vertex(n[0].first, n[0].second), vertex(n[1].first, n[1].second), vertex(n[2].first, n[2].second)};
            TriangleStream stream;
            GSMain(v, stream);
            if (amount == 0.0f) {
                require(stream.strips.size() == 1 && stream.strips[0].size() == 3, "zero keeps the native triangle");
                for (int i = 0; i < 3; ++i) {
                    const auto &o = stream.strips[0][i];
                    for (int k = 0; k < 4; ++k) require(float(o.clip[k]) == float(v[i].clip[k]), "zero keeps the native position");
                    require(float(o.uv.x) == float(v[i].uv.x) && float(o.uv.y) == float(v[i].uv.y), "zero keeps the native glare");
                }
                continue;
            }
            if (stream.strips.size() == 1 && stream.strips[0].size() == 3) {
                // Only triangles outside the view may stay native.
                int left = 0, right = 0, behind = 0;
                for (const auto &c : v) {
                    const double x = float(c.clip.x), w = float(c.clip.w);
                    left += x < -1.25 * std::fabs(w); right += x > 1.25 * std::fabs(w); behind += w <= 0;
                }
                require(left == 3 || right == 3 || behind == 3, "visible triangles are subdivided");
                for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k)
                    require(float(stream.strips[0][i].clip[k]) == float(v[i].clip[k]), "skipped triangles keep the native position");
                ++skipped;
                continue;
            }
            ++subdivided;
            const auto areaOf = [](const float3 &a, const float3 &b, const float3 &d) {
                return (double(b.x) - double(a.x)) * (double(d.z) - double(a.z)) - (double(b.z) - double(a.z)) * (double(d.x) - double(a.x)); };
            const double whole = areaOf(v[0].worldPosition, v[1].worldPosition, v[2].worldPosition);
            double sum = 0; int count = 0; size_t emitted = 0;
            for (const auto &strip : stream.strips) {
                emitted += strip.size();
                for (size_t i = 2; i < strip.size(); ++i) {
                    const auto *a = &strip[i - 2], *b = &strip[i - 1], *d = &strip[i];
                    if (i & 1) std::swap(a, b);
                    const double area = areaOf(a->worldPosition, b->worldPosition, d->worldPosition);
                    require(area / whole > 0.06 && area / whole < 0.065, "equal parts with native winding");
                    sum += area; ++count;
                    const Wr64WaterVertexData *t[3] = {a, b, d};
                    for (int e = 0; e < 3; ++e) {
                        const auto key = [](const Wr64WaterVertexData &x) { return Key{std::round(float(x.worldPosition.x) * 64) / 64, std::round(float(x.worldPosition.y) * 64) / 64, std::round(float(x.worldPosition.z) * 64) / 64}; };
                        Key k0 = key(*t[e]), k1 = key(*t[(e + 1) % 3]);
                        ++edges[k0 < k1 ? std::make_pair(k0, k1) : std::make_pair(k1, k0)];
                    }
                }
                for (const auto &o : strip) {
                    const double px = float(o.worldPosition.x), py = float(o.worldPosition.y), pz = float(o.worldPosition.z);
                    const auto exact = project(px, py, pz);
                    for (int k : {0, 1, 3}) worstClip = std::max(worstClip, std::fabs(double(float(o.clip[k])) - exact[k]) / exact[3]);
                    require(float(o.surfaceNormalCrest.w) < 1.0f && float(o.surfaceNormalCrest.y) > 0.3f, "rim mark is removed");
                    // Native plane at this point and along this view ray.
                    const float2 g = wr64WaterFlatGradient(v[0].worldPosition, v[1].worldPosition, v[2].worldPosition);
                    const double gx = float(g.x), gz = float(g.y);
                    const double flat = float(v[0].worldPosition.y) + gx * (px - float(v[0].worldPosition.x)) + gz * (pz - float(v[0].worldPosition.z));
                    largestLift = std::max(largestLift, std::fabs(py - flat));
                    const double rx = px - eye[0], ry = py - eye[1], rz = pz - eye[2], distance = std::sqrt(rx * rx + ry * ry + rz * rz);
                    const double approach = (rx * gx + rz * gz - ry) / distance;
                    if (exact[3] < 60 || approach < 0.1) continue;
                    const double k = 1 + (py - flat) / approach / distance;
                    const auto hit = project(eye[0] + rx * k, eye[1] + ry * k, eye[2] + rz * k);
                    worstDepth = std::max(worstDepth, std::fabs(double(float(o.clip.z)) / float(o.clip.w) - hit[2] / hit[3]));
                    ++depthChecks;
                }
            }
            require(count == 16 && emitted == 24 && std::fabs(sum / whole - 1) < 1e-4, "complete subdivision within the declared output");
            // Native vertices keep height and glare.
            for (int i = 0; i < 3; ++i) {
                bool found = false;
                for (const auto &strip : stream.strips) for (const auto &o : strip)
                    if (float(o.worldPosition.x) == float(v[i].worldPosition.x) && float(o.worldPosition.z) == float(v[i].worldPosition.z)) {
                        found = float(o.worldPosition.y) == float(v[i].worldPosition.y);
                        worstUv = std::max({worstUv, std::fabs(double(float(o.uv.x)) - float(v[i].uv.x)), std::fabs(double(float(o.uv.y)) - float(v[i].uv.y))});
                    }
                require(found, "native vertex height is exact");
            }
            ++triangles;
        }
        if (amount > 0) {
            int open = 0;
            for (const auto &e : edges) {
                require(e.second <= 2, "edge used at most twice");
                if (e.second != 1) continue;
                const double x = (e.first.first[0] + e.first.second[0]) / 2.0, y = (e.first.first[1] + e.first.second[1]) / 2.0, z = (e.first.first[2] + e.first.second[2]) / 2.0;
                const double row = z / 55.4256, column = x / 64.0 + row / 2;
                if (std::max({std::fabs(row), std::fabs(column), std::fabs(column - row)}) > R - 0.01) { ++open; continue; }
                const auto at = project(x, y, z);
                require(at[3] <= 0 || std::fabs(at[0]) > 1.25 * at[3], "no gap inside the view");
            }
            require(open > 0 && open <= 6 * R * 4, "watertight inside, only the rim is open");
        }
    }
    std::printf("%d triangles, lift up to %.2f, clip error %.2e, depth error %.2e over %d points, glare error %.2e\n",
        triangles, largestLift, worstClip, worstDepth, depthChecks, worstUv);
    require(skipped > 0 && subdivided > skipped / 4, "both kinds of triangles were checked");
    require(largestLift > 1 && largestLift < 25, "surface is curved within reason");
    require(worstClip < 1e-4, "screen position matches the native projection");
    require(depthChecks > 1000 && worstDepth < 2e-5, "depth equals the native surface");
    require(worstUv < 2e-3, "glare at native vertices is unchanged");

    using RT64::wr64WaterRoundness;
    require(wr64WaterRoundness(0, true).curve == 0 && wr64WaterRoundness(0, true).filter == 0, "zero is native");
    require(wr64WaterRoundness(.5f, true).curve == 1 && wr64WaterRoundness(.5f, true).filter == 0, "recommended keeps wave height");
    require(wr64WaterRoundness(1, true).curve == 1 && wr64WaterRoundness(1, true).filter == .5f, "maximum also calms the waves");
    require(wr64WaterRoundness(.5f, false).curve == 0 && wr64WaterRoundness(.5f, false).filter == .5f, "fallback is the previous filter");
    require(wr64WaterRoundness(NAN, true).curve == 0, "invalid strength is native");
    std::puts("water curve checks passed");
}
