#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace RT64 {
    // Native course numbers: 0 is Dolphin Park, 8 is Glacier Coast.
    inline constexpr uint32_t Wr64CourseCount = 9;

    // One live choice per course. The interface writes, the workload producer
    // and the renderer read. A number outside the courses never stores, and
    // reads the first course.
    template <typename T>
    class Wr64PerCourse {
        std::array<std::atomic<T>, Wr64CourseCount> values_;
    public:
        explicit Wr64PerCourse(T initial) { setAll(initial); }
        void setAll(T value) { for (auto &entry : values_) entry.store(value, std::memory_order_relaxed); }
        void set(uint32_t course, T value) {
            if (course < Wr64CourseCount) values_[course].store(value, std::memory_order_relaxed);
        }
        T get(uint32_t course) const {
            return values_[course < Wr64CourseCount ? course : 0].load(std::memory_order_relaxed);
        }
        T highest() const {
            T result = get(0);
            for (uint32_t course = 1; course < Wr64CourseCount; ++course) result = std::max(result, get(course));
            return result;
        }
    };
}
