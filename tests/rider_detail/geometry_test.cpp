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
        require(refined.size() == source.size(), "one patch per source triangle");
        using P = std::array<int16_t, 3>;
        std::map<std::pair<P, P>, int> edges;
        int reach[3]{};
        for (const auto& patch : refined) {
            require(patch.size() == Subdivision, "patch size");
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
                require(facing >= 0, "winding agrees with normals");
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
        require(std::abs(reach[0] - 20) <= slack && std::abs(reach[1] - 24) <= slack, "authored width kept");
        require(reach[2] >= 99 && reach[2] <= (curved ? 124 : 113), "authored length kept");
    }
    require(refine({}, 0).empty() && refine({}, 9).empty() && refine(source, PartCount).empty(), "empty and invalid input");
    auto flat = source; flat[0][1] = flat[0][0];
    for (uint32_t part = 0; part < PartCount; ++part) require(refine(flat, part)[0].empty(), "collapsed triangle dropped");
    std::puts("rider geometry checks passed");
}
