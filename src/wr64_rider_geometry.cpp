#include "wr64_rider_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace wr64::rider_geometry {
namespace {
struct Vec {
    double x = 0, y = 0, z = 0;
    double& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    double operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec a) { return std::sqrt(dot(a, a)); }
Vec unit(Vec a) { const double l = length(a); return l > 1e-6 ? a * (1.0 / l) : a; }
Vec rounded(Vec a) { return {std::nearbyint(a.x), std::nearbyint(a.y), std::nearbyint(a.z)}; }

struct Uv { double s = 0, t = 0; };
using Key = std::array<int16_t, 3>;
Vec position(const Vertex& v) { return {double(v.position[0]), double(v.position[1]), double(v.position[2])}; }
Vec normal(const Vertex& v) { return {double(v.normal[0]), double(v.normal[1]), double(v.normal[2])}; }

// Length of the authored normals; keeps the native lighting level.
constexpr double NormalLength = 119.0;

int16_t to16(double v) { return int16_t(std::clamp(std::nearbyint(v), -32768.0, 32767.0)); }
Vertex pack(Vec p, Uv uv, Vec n, const Vertex& source) {
    Vertex v = source;
    v.position = {to16(p.x), to16(p.y), to16(p.z)};
    v.texcoord = {to16(uv.s), to16(uv.t)};
    n = unit(n) * NormalLength;
    v.normal = {int8_t(std::nearbyint(n.x)), int8_t(std::nearbyint(n.y)), int8_t(std::nearbyint(n.z))};
    return v;
}

struct PartShape {
    bool rounded;    // Round corners off, instead of passing through each vertex.
    double strength; // Curvature, or how far corners are kept when rounding.
    double stretch;  // Lengthwise growth, so neighbouring limbs overlap at a joint.
};
// Order follows the native part table: craft, steering arm, handle, head,
// torso, hips, upper arm, forearm, hand, thigh, shin, foot.
constexpr std::array<PartShape, PartCount> Shapes{{
    {false, 1.0, 1.0}, {false, 1.0, 1.0}, {false, 1.0, 1.0}, {false, 1.0, 1.0},
    {true, 0.75, 1.0}, {true, 0.4, 1.0}, {true, 0.3, 1.06}, {true, 0.3, 1.05},
    {false, 0.7, 1.0}, {true, 0.6, 1.12}, {true, 0.6, 1.1}, {false, 0.7, 1.0},
}};

// ---- Curved patches (PN triangles) for hard-surfaced parts.
std::vector<std::vector<Triangle>> curve(const std::vector<Triangle>& triangles, double strength) {
    constexpr int N = 4;
    constexpr double Crease = 0.35;
    std::map<Key, std::map<std::array<int, 3>, Vec>> authored;
    std::map<std::pair<Key, Key>, int> edgeUses;
    const auto edgeKey = [](const Key& a, const Key& b) { return a < b ? std::pair{a, b} : std::pair{b, a}; };
    for (const auto& t : triangles) for (int i = 0; i < 3; ++i) {
        const Vec n = unit(normal(t[i]));
        authored[t[i].position][{int(std::nearbyint(n.x * 100)), int(std::nearbyint(n.y * 100)),
            int(std::nearbyint(n.z * 100))}] = n;
        ++edgeUses[edgeKey(t[i].position, t[(i + 1) % 3].position)];
    }
    struct Shared { Vec normal; double spread; };
    std::map<Key, Shared> shared;
    for (const auto& [key, normals] : authored) {
        Vec sum;
        for (const auto& [ignored, n] : normals) sum = sum + n;
        sum = unit(sum);
        double spread = 1;
        for (const auto& [ignored, n] : normals) spread = std::min(spread, dot(sum, n));
        shared[key] = {sum, spread};
    }
    // Control point next to a. Open edges and sharp creases stay straight.
    const auto control = [&](const Vertex& va, const Vertex& vb) {
        const Vec a = position(va), b = position(vb), q = (a * 2 + b) * (1.0 / 3.0);
        const auto& s = shared.at(va.position);
        if (edgeUses.at(edgeKey(va.position, vb.position)) < 2 || s.spread < Crease) return q;
        Vec offset = s.normal * (dot(b - a, s.normal) / 3);
        const double size = length(offset), limit = length(b - a) * 0.12;
        if (size > limit) offset = offset * (limit / size);
        return q - offset * strength;
    };
    // Both sides of an edge read the same points, so rounding cannot open it.
    std::map<std::pair<Key, Key>, std::array<Vec, N + 1>> edges;
    const auto edgePoint = [&](const Vertex& a, const Vertex& b, int step) {
        const bool swap = b.position < a.position;
        const Vertex& lo = swap ? b : a;
        const Vertex& hi = swap ? a : b;
        const auto [entry, added] = edges.try_emplace({lo.position, hi.position});
        if (added) {
            const Vec p0 = position(lo), p3 = position(hi), p1 = control(lo, hi), p2 = control(hi, lo);
            for (int i = 0; i <= N; ++i) {
                const double v = double(i) / N, u = 1 - v;
                entry->second[i] = rounded(p0 * (u * u * u) + p1 * (3 * u * u * v) + p2 * (3 * u * v * v) + p3 * (v * v * v));
            }
        }
        return entry->second[swap ? N - step : step];
    };

    std::vector<std::vector<Triangle>> result(triangles.size());
    for (size_t index = 0; index < triangles.size(); ++index) {
        const auto& t = triangles[index];
        if (t[0].position == t[1].position || t[1].position == t[2].position || t[2].position == t[0].position) continue;
        const Vec a = position(t[0]), b = position(t[1]), c = position(t[2]);
        const Vec ab = control(t[0], t[1]), ba = control(t[1], t[0]), bc = control(t[1], t[2]);
        const Vec cb = control(t[2], t[1]), ca = control(t[2], t[0]), ac = control(t[0], t[2]);
        const Vec mean = (ab + ba + bc + cb + ca + ac) * (1.0 / 6.0);
        const Vec middle = mean + (mean - (a + b + c) * (1.0 / 3.0)) * 0.5;
        std::array<std::array<Vertex, N + 1>, N + 1> grid{};
        for (int i = 0; i <= N; ++i) for (int j = 0; i + j <= N; ++j) {
            const double v = double(i) / N, w = double(j) / N, u = 1 - v - w;
            Vec p;
            if (j == 0) p = edgePoint(t[0], t[1], i);
            else if (i == 0) p = edgePoint(t[0], t[2], j);
            else if (i + j == N) p = edgePoint(t[1], t[2], j);
            else p = a * (u * u * u) + b * (v * v * v) + c * (w * w * w) +
                (ab * (u * u * v) + ba * (u * v * v) + bc * (v * v * w) + cb * (v * w * w) +
                    ca * (u * w * w) + ac * (u * u * w)) * 3 + middle * (6 * u * v * w);
            const auto mix = [&](int k) { return t[0].texcoord[k] * u + t[1].texcoord[k] * v + t[2].texcoord[k] * w; };
            grid[i][j] = pack(p, {mix(0), mix(1)}, normal(t[0]) * u + normal(t[1]) * v + normal(t[2]) * w, t[0]);
        }
        auto& out = result[index];
        for (int i = 0; i < N; ++i) for (int j = 0; i + j < N; ++j) {
            out.push_back({grid[i][j], grid[i + 1][j], grid[i][j + 1]});
            if (i + j < N - 1) out.push_back({grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]});
        }
    }
    return result;
}

// ---- Rounded parts (Loop subdivision), refitted to the authored bounds.
struct Mesh {
    struct Face { std::array<uint32_t, 3> v; std::array<Uv, 3> uv; size_t source; };
    std::vector<Vec> points;
    std::vector<Face> faces;
};
struct Topology {
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> edges; // Opposite vertices.
    std::vector<std::set<uint32_t>> neighbours, border;
};
std::pair<uint32_t, uint32_t> edgeOf(uint32_t a, uint32_t b) { return {std::min(a, b), std::max(a, b)}; }
Topology topology(const Mesh& mesh) {
    Topology t;
    t.neighbours.resize(mesh.points.size());
    t.border.resize(mesh.points.size());
    for (const auto& f : mesh.faces) for (int i = 0; i < 3; ++i)
        t.edges[edgeOf(f.v[i], f.v[(i + 1) % 3])].push_back(f.v[(i + 2) % 3]);
    for (const auto& [edge, opposite] : t.edges) {
        const auto [a, b] = edge;
        t.neighbours[a].insert(b); t.neighbours[b].insert(a);
        if (opposite.size() != 2) { t.border[a].insert(b); t.border[b].insert(a); }
    }
    return t;
}
std::vector<Vec> relax(const std::vector<Vec>& points, const Topology& t, bool limit) {
    std::vector<Vec> out = points;
    for (size_t i = 0; i < points.size(); ++i) {
        const auto& ring = t.border[i].size() >= 2 ? t.border[i] : t.neighbours[i];
        Vec sum;
        for (const uint32_t j : ring) sum = sum + points[j];
        if (t.border[i].size() >= 2) {
            if (ring.size() == 2) out[i] = limit ? (points[i] * 4 + sum) * (1.0 / 6.0) : points[i] * 0.75 + sum * 0.125;
            continue; // A junction of several open edges stays fixed.
        }
        const double n = double(ring.size());
        if (ring.size() < 3) continue;
        const double c = 3.0 / 8.0 + std::cos(2 * 3.14159265358979323846 / n) / 4;
        double beta = (5.0 / 8.0 - c * c) / n;
        if (limit) beta = 1 / (n + 3 / (8 * beta));
        out[i] = points[i] * (1 - n * beta) + sum * beta;
    }
    return out;
}
void subdivide(Mesh& mesh) {
    const Topology t = topology(mesh);
    std::vector<Vec> points = relax(mesh.points, t, false);
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> middle;
    for (const auto& [edge, opposite] : t.edges) {
        const Vec ends = mesh.points[edge.first] + mesh.points[edge.second];
        middle[edge] = uint32_t(points.size());
        points.push_back(opposite.size() == 2 ?
            ends * (3.0 / 8.0) + (mesh.points[opposite[0]] + mesh.points[opposite[1]]) * (1.0 / 8.0) : ends * 0.5);
    }
    std::vector<Mesh::Face> faces;
    faces.reserve(mesh.faces.size() * 4);
    for (const auto& f : mesh.faces) {
        std::array<uint32_t, 3> m{};
        std::array<Uv, 3> uv{};
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            m[i] = middle.at(edgeOf(f.v[i], f.v[j]));
            uv[i] = {(f.uv[i].s + f.uv[j].s) / 2, (f.uv[i].t + f.uv[j].t) / 2};
        }
        faces.push_back({{f.v[0], m[0], m[2]}, {f.uv[0], uv[0], uv[2]}, f.source});
        faces.push_back({{m[0], f.v[1], m[1]}, {uv[0], f.uv[1], uv[1]}, f.source});
        faces.push_back({{m[2], m[1], f.v[2]}, {uv[2], uv[1], f.uv[2]}, f.source});
        faces.push_back({m, uv, f.source});
    }
    mesh.points = std::move(points);
    mesh.faces = std::move(faces);
}
std::pair<Vec, Vec> bounds(const std::vector<Vec>& points) {
    Vec lo = points.front(), hi = lo;
    for (const Vec& p : points) for (int i = 0; i < 3; ++i) {
        lo[i] = std::min(lo[i], p[i]);
        hi[i] = std::max(hi[i], p[i]);
    }
    return {lo, hi};
}
std::vector<std::vector<Triangle>> round(const std::vector<Triangle>& triangles, const PartShape& shape) {
    std::vector<std::vector<Triangle>> result(triangles.size());
    Mesh mesh;
    std::map<Key, uint32_t> welded;
    double facing = 0;
    for (size_t index = 0; index < triangles.size(); ++index) {
        const auto& t = triangles[index];
        if (t[0].position == t[1].position || t[1].position == t[2].position || t[2].position == t[0].position) continue;
        Mesh::Face face{};
        face.source = index;
        for (int i = 0; i < 3; ++i) {
            const auto [entry, added] = welded.try_emplace(t[i].position, uint32_t(mesh.points.size()));
            if (added) mesh.points.push_back(position(t[i]));
            face.v[i] = entry->second;
            face.uv[i] = {double(t[i].texcoord[0]), double(t[i].texcoord[1])};
        }
        mesh.faces.push_back(face);
        const double side = dot(cross(position(t[1]) - position(t[0]), position(t[2]) - position(t[0])),
            normal(t[0]) + normal(t[1]) + normal(t[2]));
        facing += side > 0 ? 1 : side < 0 ? -1 : 0;
    }
    if (mesh.faces.empty()) return result;
    const auto [lo, hi] = bounds(mesh.points);
    const std::vector<Vec> settled = relax(mesh.points, topology(mesh), true);
    for (size_t i = 0; i < mesh.points.size(); ++i)
        mesh.points[i] = mesh.points[i] + (mesh.points[i] - settled[i]) * shape.strength;
    subdivide(mesh);
    subdivide(mesh);

    // Rounding pulls the surface inwards. Restore the authored size.
    const auto [newLo, newHi] = bounds(mesh.points);
    Vec scale{1, 1, 1};
    for (int i = 0; i < 3; ++i) if (newHi[i] - newLo[i] > 1e-6)
        scale[i] = (hi[i] - lo[i]) / (newHi[i] - newLo[i]) * (i == 2 ? shape.stretch : 1.0);
    for (Vec& p : mesh.points) {
        for (int i = 0; i < 3; ++i) p[i] = (p[i] - (newLo[i] + newHi[i]) / 2) * scale[i] + (lo[i] + hi[i]) / 2;
    }
    std::vector<Vec> normals(mesh.points.size());
    for (const auto& f : mesh.faces) {
        const Vec n = cross(mesh.points[f.v[1]] - mesh.points[f.v[0]], mesh.points[f.v[2]] - mesh.points[f.v[0]]) *
            (facing >= 0 ? 1.0 : -1.0);
        for (const uint32_t v : f.v) normals[v] = normals[v] + n;
    }
    for (const auto& f : mesh.faces) {
        Triangle t;
        for (int i = 0; i < 3; ++i) t[i] = pack(mesh.points[f.v[i]], f.uv[i], normals[f.v[i]], triangles[f.source][0]);
        result[f.source].push_back(t);
    }
    return result;
}

// ---- The near hand: eight triangles forming a prism around the handlebar.
// Its painted texture already shows four fingers side by side along x, the
// back of the hand at high y and the palm at low y, in every rider's file. The
// surface is reshaped to match, while each point keeps its texture coordinates.
std::vector<std::vector<Triangle>> fist(const std::vector<Triangle>& triangles) {
    constexpr int N = 12; // Three steps per finger, on the painted gaps.
    std::set<Key> corners;
    for (const auto& t : triangles) for (const auto& v : t) corners.insert(v.position);
    if (triangles.size() != 8 || corners.size() != 6) return {};
    std::vector<Key> byX(corners.begin(), corners.end()); // Key order starts with x.
    if (byX[4][0] - byX[3][0] < 15) return {};
    // Prism corner as weights: ridge, side (-1 palm, 1 back), end (-1 wrist, 1 knuckles).
    struct Corner { int ridge, side, end; };
    std::map<Key, Corner> role;
    const auto at = [&](int i) { return Vec{double(byX[i][0]), double(byX[i][1]), double(byX[i][2])}; };
    std::sort(byX.begin(), byX.begin() + 4, [](const Key& a, const Key& b) { return a[2] < b[2]; });
    for (int end = 0; end < 2; ++end) if (byX[end * 2][1] > byX[end * 2 + 1][1]) std::swap(byX[end * 2], byX[end * 2 + 1]);
    if (byX[4][2] > byX[5][2]) std::swap(byX[4], byX[5]);
    if (byX[2][2] - byX[1][2] < 20 || byX[5][2] - byX[4][2] < 20 || byX[1][1] - byX[0][1] < 10 || byX[3][1] - byX[2][1] < 10) return {};
    for (int i = 0; i < 4; ++i) role[byX[i]] = {0, i & 1 ? 1 : -1, i & 2 ? 1 : -1};
    for (int i = 4; i < 6; ++i) role[byX[i]] = {1, 0, i == 5 ? 1 : -1};

    const auto smooth = [](double lo, double hi, double v) {
        v = std::clamp((v - lo) / (hi - lo), 0.0, 1.0);
        return v * v * (3 - 2 * v);
    };
    const auto shape = [&](double across, double side, double end) {
        // Height and length of the section at this finger; it closes at the
        // little finger, where the prism only had an edge.
        const double close = std::sqrt(std::max(0.0, 1 - std::pow(across, 6)));
        const double rim = 0.86 + 0.14 * smooth(0, 0.2, across);
        const double height = close * rim * (1 - 0.2 * across), length = rim * (0.72 + 0.28 * close) * (1 - 0.1 * across);
        const double reach = std::max(std::abs(side), std::abs(end));
        double round = 1;
        if (reach > 0) round = reach / std::pow(std::pow(std::abs(side), 2.8) + std::pow(std::abs(end), 2.8), 1 / 2.8);
        // Gaps between the fingers, deepest at the knuckles and fingertips.
        const double phase = std::cos(across * 8 * 3.14159265358979323846);
        const double gap = across > 0.1 && across < 0.9 ? std::max(0.0, phase) : 0;
        const double fingers = side > 0 ? smooth(0.0, 0.7, end) : smooth(-0.15, 0.3, end);
        // Fold between the curled fingertips and the palm.
        const double fold = smooth(0.35, 0.9, -side) * std::exp(-std::pow((end + 0.12) / 0.16, 2)) * smooth(0.1, 0.35, across);
        const double knuckle = 0.06 * smooth(0.2, 0.8, side) * std::exp(-std::pow((end - 0.6) / 0.3, 2)) * std::max(0.0, -phase);
        const double radius = 1.06 * round * (1 - 0.17 * gap * fingers * reach - 0.2 * fold + knuckle);

        const double w = (end * radius * length + 1) / 2, v = std::clamp((end + 1) / 2, 0.0, 1.0);
        const auto mix = [](Vec a, Vec b, double t) { return a * (1 - t) + b * t; };
        const Vec low = mix(at(0), at(2), v), high = mix(at(1), at(3), v), ridge = mix(at(4), at(5), v);
        const Vec middle = (low + high) * 0.5;
        Vec p;
        p.x = middle.x + (ridge.x - middle.x) * across - 4 * (1 - smooth(0, 0.12, across)) * (1 - reach * reach);
        p.y = middle.y + (ridge.y - middle.y) * across * 0.5 + (high.y - low.y) / 2 * side * radius * height;
        const double wrist = (at(0).z + at(1).z) / 2 * (1 - across) + at(4).z * across;
        const double front = (at(2).z + at(3).z) / 2 * (1 - across) + at(5).z * across;
        p.z = wrist + (front - wrist) * w;
        return p;
    };

    // Shared points have the same whole-number weights in every patch.
    using Weights = std::array<int, 3>;
    struct Point { Vec position, normal; };
    std::map<Weights, Point> points;
    struct Grid { std::array<std::array<Weights, N + 1>, N + 1> at; };
    std::vector<Grid> grids(triangles.size());
    std::vector<std::vector<Triangle>> result(triangles.size());
    double facing = 0;
    const auto each = [&](auto&& visit) {
        for (int i = 0; i < N; ++i) for (int j = 0; i + j < N; ++j) {
            visit(i, j, i + 1, j, i, j + 1);
            if (i + j < N - 1) visit(i + 1, j, i + 1, j + 1, i, j + 1);
        }
    };
    for (size_t index = 0; index < triangles.size(); ++index) {
        const auto& t = triangles[index];
        if (t[0].position == t[1].position || t[1].position == t[2].position || t[2].position == t[0].position) return {};
        const double side = dot(cross(position(t[1]) - position(t[0]), position(t[2]) - position(t[0])),
            normal(t[0]) + normal(t[1]) + normal(t[2]));
        facing += side > 0 ? 1 : side < 0 ? -1 : 0;
        const Corner& a = role.at(t[0].position);
        const Corner& b = role.at(t[1].position);
        const Corner& c = role.at(t[2].position);
        for (int i = 0; i <= N; ++i) for (int j = 0; i + j <= N; ++j) {
            const int k = N - i - j;
            const Weights w{a.ridge * k + b.ridge * i + c.ridge * j, a.side * k + b.side * i + c.side * j,
                a.end * k + b.end * i + c.end * j};
            grids[index].at[i][j] = w;
            if (!points.contains(w))
                points[w].position = shape(double(w[0]) / N, w[0] == N ? 0 : double(w[1]) / (N - w[0]), double(w[2]) / N);
        }
        each([&](int i0, int j0, int i1, int j1, int i2, int j2) {
            auto &p = points[grids[index].at[i0][j0]], &q = points[grids[index].at[i1][j1]], &r = points[grids[index].at[i2][j2]];
            const Vec n = cross(q.position - p.position, r.position - p.position);
            p.normal = p.normal + n; q.normal = q.normal + n; r.normal = r.normal + n;
        });
    }
    for (size_t index = 0; index < triangles.size(); ++index) {
        const auto& t = triangles[index];
        const auto make = [&](int i, int j) {
            const double v = double(i) / N, w = double(j) / N, u = 1 - v - w;
            const auto mix = [&](int k) { return t[0].texcoord[k] * u + t[1].texcoord[k] * v + t[2].texcoord[k] * w; };
            const Point& p = points[grids[index].at[i][j]];
            return pack(p.position, {mix(0), mix(1)}, p.normal * (facing >= 0 ? 1.0 : -1.0), t[0]);
        };
        each([&](int i0, int j0, int i1, int j1, int i2, int j2) {
            result[index].push_back({make(i0, j0), make(i1, j1), make(i2, j2)});
        });
    }
    return result;
}
}

std::vector<std::vector<Triangle>> refine(const std::vector<Triangle>& triangles, uint32_t part) {
    if (part >= PartCount) return {};
    if (part == HandPart) if (auto hand = fist(triangles); !hand.empty()) return hand;
    const auto& shape = Shapes[part];
    return shape.rounded ? round(triangles, shape) : curve(triangles, shape.strength);
}
}
