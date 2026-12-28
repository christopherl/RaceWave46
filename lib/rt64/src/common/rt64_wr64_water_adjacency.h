#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace RT64 {
    // Reflection shading topology only. Positions and indices used to rasterize
    // the water are never modified. The GPU evaluates incident face normals
    // from its current presentation-time world-position buffer.
    struct Wr64WaterAdjacency {
        // Optional exact presentation identity: velocity XYZ, field info XYZW,
        // previous field height, X shift, and Z shift. Equal native endpoints
        // alone are insufficient when their displayed trajectories differ.
        using Payload = std::array<uint32_t, 10>;
        // One uint2 header per global vertex: absolute byte offset, face count.
        // Incident entries are uint3 global vertex indices. Welded vertices
        // share one list; unreferenced or collapsed-only vertices have count 0.
        std::vector<uint32_t> words;
        uint32_t validNodes = 0;
        uint32_t weldDuplicates = 0;
        uint32_t triangles = 0;
        const char *error = "";

        bool build(uint32_t vertexCount, const std::vector<float> &posFloats,
            const std::vector<uint16_t> &worldIndices,
            const std::vector<uint32_t> &acceptedWaterIndices,
            const std::vector<Payload> &presentation = {}) {
            words.clear();
            validNodes = weldDuplicates = triangles = 0;
            error = "";
            const auto reject = [&](const char *reason) {
                error = reason;
                return false;
            };
            const uint64_t headerWords = uint64_t(vertexCount) * 2;
            constexpr uint64_t MaxWords = uint64_t(UINT32_MAX) / sizeof(uint32_t);
            if (headerWords > MaxWords) return reject("header-overflow");
            if (posFloats.size() != uint64_t(vertexCount) * 3 || worldIndices.size() != vertexCount)
                return reject("vertex-array-size");
            if (!presentation.empty() && presentation.size() != vertexCount)
                return reject("presentation-array-size");
            if (acceptedWaterIndices.size() % 3 != 0) return reject("incomplete-triangle");

            // Ascending source IDs make representatives independent of draw
            // traversal order. Group only accepted water: scenery at matching
            // coordinates must never contribute a normal.
            // This runs for every presented frame, so it uses flat arrays: a
            // continued wave sheet has several thousand vertices.
            std::vector<uint8_t> isReferenced(vertexCount, 0);
            for (uint32_t vertex : acceptedWaterIndices) {
                if (vertex >= vertexCount) return reject("vertex-index-out-of-range");
                isReferenced[vertex] = 1;
            }
            std::vector<uint32_t> referenced;
            for (uint32_t vertex = 0; vertex < vertexCount; ++vertex)
                if (isReferenced[vertex]) referenced.push_back(vertex);

            using Key = std::array<uint32_t, 14>;
            using Face = std::array<uint32_t, 3>;
            constexpr uint32_t None = UINT32_MAX;
            size_t slots = 16;
            while (slots < referenced.size() * 2) slots *= 2;
            std::vector<uint32_t> groupBySlot(slots, None);
            std::vector<Key> keys;
            keys.reserve(referenced.size());
            std::vector<uint32_t> groupByVertex(vertexCount, None);
            std::vector<uint32_t> representatives;
            representatives.reserve(referenced.size());
            for (uint32_t vertex : referenced) {
                // Exact bits (except canonical signed zero) and the draw's world
                // transform prevent accidental welds. No distance tolerance.
                Key key = {worldIndices[vertex], 0, 0, 0};
                for (uint32_t component = 0; component < 3; ++component) {
                    float coordinate = posFloats[size_t(vertex) * 3 + component];
                    if (!std::isfinite(coordinate)) return reject("nonfinite-water-position");
                    if (coordinate == 0.0f) coordinate = 0.0f;
                    std::memcpy(&key[component + 1], &coordinate, sizeof(coordinate));
                }
                if (!presentation.empty())
                    std::copy(presentation[vertex].begin(), presentation[vertex].end(), key.begin() + 4);
                uint64_t hash = 0;
                for (uint32_t word : key) hash = (hash ^ word) * 0x9E3779B97F4A7C15ULL, hash ^= hash >> 32;
                size_t slot = size_t(hash) & (slots - 1);
                while (groupBySlot[slot] != None && keys[groupBySlot[slot]] != key) slot = (slot + 1) & (slots - 1);
                if (groupBySlot[slot] == None) {
                    groupBySlot[slot] = uint32_t(representatives.size());
                    representatives.push_back(vertex);
                    keys.push_back(key);
                }
                groupByVertex[vertex] = groupBySlot[slot];
            }

            // Faces in submission order, chained once through each corner.
            std::vector<Face> faces;
            std::vector<uint32_t> nextLink;
            faces.reserve(acceptedWaterIndices.size() / 3);
            nextLink.reserve(acceptedWaterIndices.size());
            std::vector<uint32_t> head(representatives.size(), None), valence(representatives.size(), 0);
            uint64_t incidentWords = 0;
            for (size_t index = 0; index < acceptedWaterIndices.size(); index += 3) {
                const uint32_t corner[3] = {groupByVertex[acceptedWaterIndices[index]],
                    groupByVertex[acceptedWaterIndices[index + 1]], groupByVertex[acceptedWaterIndices[index + 2]]};
                if (corner[0] == corner[1] || corner[0] == corner[2] || corner[1] == corner[2]) continue;
                Face canonical = {representatives[corner[0]], representatives[corner[1]], representatives[corner[2]]};
                std::sort(canonical.begin(), canonical.end());
                bool duplicate = false;
                for (uint32_t link = head[corner[0]]; link != None && !duplicate; link = nextLink[link])
                    duplicate = faces[link / 3] == canonical;
                if (duplicate) continue;
                for (uint32_t group : corner) if (valence[group] >= 64) return reject("water-valence-exceeds-64");
                if (headerWords + incidentWords + 9 > MaxWords) return reject("adjacency-byte-offset-overflow");
                for (uint32_t group : corner) {
                    nextLink.push_back(head[group]);
                    head[group] = uint32_t(nextLink.size() - 1);
                    ++valence[group];
                }
                faces.push_back(canonical);
                incidentWords += 9;
            }

            std::vector<uint32_t> packed(size_t(headerWords + incidentWords), 0);
            std::vector<uint32_t> offsets(representatives.size(), 0);
            uint32_t populated = 0;
            size_t cursor = size_t(headerWords);
            for (size_t group = 0; group < representatives.size(); ++group) {
                if (!valence[group]) continue;
                offsets[group] = uint32_t(cursor * sizeof(uint32_t));
                cursor += size_t(valence[group]) * 3;
                ++populated;
                // The chain runs backwards.
                size_t write = cursor;
                for (uint32_t link = head[group]; link != None; link = nextLink[link]) {
                    write -= 3;
                    std::copy(faces[link / 3].begin(), faces[link / 3].end(), packed.begin() + write);
                }
            }
            for (uint32_t vertex : referenced) {
                const uint32_t group = groupByVertex[vertex];
                packed[size_t(vertex) * 2] = offsets[group];
                packed[size_t(vertex) * 2 + 1] = valence[group];
            }
            words.swap(packed);
            validNodes = populated;
            weldDuplicates = uint32_t(referenced.size() - representatives.size());
            triangles = uint32_t(faces.size());
            return true;
        }
    };
}
