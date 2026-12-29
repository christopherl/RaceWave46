#pragma once
#include <array>
#include <cstdint>
#include <vector>

// Curved subdivision for the native rider and watercraft parts. Pure geometry:
// no game memory, assets or renderer state.
namespace wr64::rider_geometry {
struct Vertex {
    std::array<int16_t, 3> position{};
    uint16_t flag = 0;
    std::array<int16_t, 2> texcoord{};
    std::array<int8_t, 3> normal{};
    uint8_t alpha = 0;
    bool operator==(const Vertex&) const = default;
};
using Triangle = std::array<Vertex, 3>;

constexpr uint32_t PartCount = 12;
constexpr uint32_t Subdivision = 16, BodySubdivision = 8 * 8;
constexpr uint32_t HandPart = 8, HandSubdivision = 12 * 12;

// One entry per input triangle, in input order, so each patch keeps the
// texture state of its source. An entry is empty for a collapsed triangle.
// The native near hand is a bare three-sided prism and becomes a closed fist.
std::vector<std::vector<Triangle>> refine(const std::vector<Triangle>& triangles, uint32_t part);
}
