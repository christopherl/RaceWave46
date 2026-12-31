#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace RT64 {
    // A colored lamp of the scenery. The water below it shows its light, only on
    // the side it faces; one without a direction shines all around.
    struct Wr64Lamp {
        std::array<float, 3> at{}, color{};
        std::array<float, 2> outward{}; // Across the ground, x and z.
    };

    // The scenery hands over the lamps of a course when it loads.
    class Wr64Lamps {
        mutable std::mutex mutex_;
        std::shared_ptr<const std::vector<Wr64Lamp>> lamps_;
    public:
        void set(std::vector<Wr64Lamp> lamps) {
            auto next = lamps.empty() ? nullptr : std::make_shared<const std::vector<Wr64Lamp>>(std::move(lamps));
            const std::scoped_lock lock(mutex_);
            lamps_ = std::move(next);
        }
        std::shared_ptr<const std::vector<Wr64Lamp>> get() const {
            const std::scoped_lock lock(mutex_);
            return lamps_;
        }
    };
    inline Wr64Lamps wr64Lamps;

    // As in the water shader.
    struct Wr64LampRecord { float at[3], strength; float color[3], reserved; float outward[2], padding[2]; };
    inline constexpr size_t Wr64LampCount = 28; // Must match WR64_LAMPS.

    // The lamps nearest to a place. The farthest of them are dim, so that none
    // appears or goes out at once when the place moves.
    inline std::array<Wr64LampRecord, Wr64LampCount> wr64NearestLamps(const std::vector<Wr64Lamp> &lamps, float x, float z) {
        std::array<Wr64LampRecord, Wr64LampCount> result{};
        std::vector<std::pair<float, const Wr64Lamp *>> order;
        order.reserve(lamps.size());
        for (const Wr64Lamp &lamp : lamps) order.push_back({ std::hypot(lamp.at[0] - x, lamp.at[2] - z), &lamp });
        const size_t count = std::min(order.size(), Wr64LampCount + 1);
        std::partial_sort(order.begin(), order.begin() + count, order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        const float reach = order.size() > Wr64LampCount ? order[Wr64LampCount].first : 1e9f;
        for (size_t i = 0; i < std::min(count, Wr64LampCount); ++i) {
            const Wr64Lamp &lamp = *order[i].second;
            const float strength = std::clamp((reach - order[i].first) / (reach * 0.2f), 0.0f, 1.0f);
            result[i] = { { lamp.at[0], lamp.at[1], lamp.at[2] }, strength, { lamp.color[0], lamp.color[1], lamp.color[2] }, 0.0f, { lamp.outward[0], lamp.outward[1] }, {} };
        }
        return result;
    }
}
