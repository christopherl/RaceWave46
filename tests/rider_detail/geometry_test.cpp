#include "wr64_rider_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>

using namespace wr64::rider_geometry;
namespace {
void require(bool good, const char* reason) { if (!good) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); } }
// A closed box limb along Z with outward normals, like the native arms.
std::vector<Triangle> box(int16_t w, int16_t h, int16_t l) {
    std::array<Vertex, 8> v{};
    for (int i = 0; i < 8; ++i) {
        const int x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1, z = i & 4 ? 1 : -1;
        v[i].position = {int16_t(x * w), int16_t(y * h), int16_t(z * l)};
        v[i].normal = {int8_t(x * 69), int8_t(y * 69), int8_t(z * 69)};
        v[i].texcoord = {int16_t(x * 512), int16_t(z * 512)};
        v[i].alpha = 0xFF;
    }
    std::vector<Triangle> out;
    const int q[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (const auto& f : q) {
        out.push_back({v[f[0]], v[f[1]], v[f[2]]});
        out.push_back({v[f[0]], v[f[2]], v[f[3]]});
    }
    return out;
}
}
int main() {
    const auto source = box(20, 24, 100);
    for (uint32_t part = 0; part < PartCount; ++part) {
        const auto refined = refine(source, part);
        // Arms and legs swell and thin like limbs; other parts keep their width.
        const bool limb = part == 6 || part == 7 || part == 9 || part == 10;
        require(refined.size() == source.size(), "one patch per source triangle");
        using P = std::array<int16_t, 3>;
        std::map<std::pair<P, P>, int> edges;
        int reach[3]{};
        for (const auto& patch : refined) {
            require(patch.size() == (limb ? BodySubdivision : Subdivision), "patch size");
            for (const auto& t : patch) {
                double facing = 0;
                double e[2][3];
                for (int k = 0; k < 3; ++k) { e[0][k] = t[1].position[k] - t[0].position[k]; e[1][k] = t[2].position[k] - t[0].position[k]; }
                const double c[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
                for (int i = 0; i < 3; ++i) {
                    ++edges[{t[i].position, t[(i + 1) % 3].position}];
                    double length = 0;
                    for (int k = 0; k < 3; ++k) {
                        reach[k] = std::max(reach[k], std::abs(int(t[i].position[k])));
                        facing += c[k] * t[i].normal[k];
                        length += double(t[i].normal[k]) * t[i].normal[k];
                    }
                    require(std::abs(std::sqrt(length) - 119) < 2, "native lighting level");
                    require(t[i].alpha == 0xFF && std::abs(t[i].texcoord[0]) <= 512, "attributes stay in range");
                }
                // Rounding to whole units may tip a sliver of no visible size.
                require(facing >= 0 || std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) < 8, "winding agrees with normals");
            }
        }
        // Every directed edge must meet its opposite: no cracks.
        for (const auto& [edge, count] : edges) if (edge.first != edge.second) {
            const auto other = edges.find({edge.second, edge.first});
            require(other != edges.end() && other->second == count, "closed parts stay closed");
        }
        // Rounded parts are refitted; curved hard surfaces may only bulge a little.
        const bool curved = part < 4 || part == 8 || part == 11;
        const int slack = curved ? 24 : 1;
        std::printf("part %u reaches %d %d %d\n", part, reach[0], reach[1], reach[2]);
        if (limb) require(reach[0] >= 14 && reach[0] <= 22 && reach[1] >= 17 && reach[1] <= 27, "limb width stays close");
        else require(std::abs(reach[0] - 20) <= slack && std::abs(reach[1] - 24) <= slack, "authored width kept");
        require(reach[2] >= 99 && reach[2] <= (curved || limb ? 124 : 113), "authored length kept");
    }
    require(refine({}, 0).empty() && refine({}, 9).empty() && refine(source, PartCount).empty(), "empty and invalid input");
    auto flat = source; flat[0][1] = flat[0][0];
    for (uint32_t part = 0; part < PartCount; ++part) require(refine(flat, part)[0].empty(), "collapsed triangle dropped");
    // The near hand: a closed three-sided prism becomes a fist of similar size.
    {
        const int16_t c[6][3] = {{-19, -20, 56}, {-19, 20, 56}, {-14, -17, -3}, {-14, 17, -3}, {24, 0, -5}, {27, -1, 50}};
        const int f[8][3] = {{2, 4, 0}, {4, 5, 0}, {2, 3, 4}, {0, 5, 1}, {2, 0, 1}, {2, 1, 3}, {5, 4, 3}, {3, 1, 5}};
        std::vector<Triangle> prism;
        for (const auto& corner : f) {
            Triangle t{};
            for (int i = 0; i < 3; ++i) {
                const auto* p = c[corner[i]];
                t[i].position = {p[0], p[1], p[2]};
                t[i].normal = {int8_t(p[0] * 2), int8_t(p[1] * 2), int8_t((p[2] - 26) * 2)};
                t[i].texcoord = {int16_t(corner[i] * 50), int16_t(corner[i] * 90)};
            }
            prism.push_back(t);
        }
        const auto hand = refine(prism, HandPart);
        using P = std::array<int16_t, 3>;
        std::map<std::pair<P, P>, int> edges;
        int lo[3] = {999, 999, 999}, hi[3] = {-999, -999, -999};
        double volume = 0;
        for (size_t patch = 0; patch < hand.size(); ++patch) {
            require(hand[patch].size() == HandSubdivision, "hand patch size");
            require(hand[patch].front()[0].texcoord == prism[patch][0].texcoord, "hand keeps its texture corners");
            for (const auto& t : hand[patch]) {
                const auto &a = t[0].position, &b = t[1].position, &d = t[2].position;
                volume += a[0] * (b[1] * d[2] - b[2] * d[1]) - a[1] * (b[0] * d[2] - b[2] * d[0]) + a[2] * (b[0] * d[1] - b[1] * d[0]);
                for (int i = 0; i < 3; ++i) {
                    ++edges[{t[i].position, t[(i + 1) % 3].position}];
                    for (int k = 0; k < 3; ++k) { lo[k] = std::min<int>(lo[k], t[i].position[k]); hi[k] = std::max<int>(hi[k], t[i].position[k]); }
                }
            }
        }
        for (const auto& [edge, count] : edges) if (edge.first != edge.second) {
            const auto other = edges.find({edge.second, edge.first});
            require(other != edges.end() && other->second == count, "hand stays closed");
        }
        std::printf("hand x %d..%d y %d..%d z %d..%d volume %.0f\n", lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], volume / 6);
        require(lo[0] >= -26 && hi[0] <= 30 && lo[1] >= -24 && hi[1] <= 24 && lo[2] >= -9 && hi[2] <= 62, "hand keeps its size");
        require(std::abs(volume) / 6 > 35000, "hand is solid");
        auto odd = prism; odd.pop_back();
        require(refine(odd, HandPart)[0].size() == Subdivision, "other hands keep the smooth curve");
    }
    std::puts("rider geometry checks passed");
}
