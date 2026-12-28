#include "common/rt64_wr64_sparse_assignment.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>

struct P { double x, y; int kind; };

// Every way to pair a handful of items, as reference.
static void every(const std::vector<std::vector<double>> &c, size_t row, std::vector<bool> &taken, int pairs, double sum, int &bestPairs, double &best) {
    if (row == c.size()) {
        if (pairs > bestPairs || (pairs == bestPairs && sum < best)) { bestPairs = pairs; best = sum; }
        return;
    }
    every(c, row + 1, taken, pairs, sum, bestPairs, best);
    for (size_t k = 0; k < taken.size(); ++k) if (!taken[k] && c[row][k] >= 0) {
        taken[k] = true; every(c, row + 1, taken, pairs + 1, sum + c[row][k], bestPairs, best); taken[k] = false;
    }
}

int main() {
    std::mt19937 random(7);
    const auto real = [&](double range) { return std::uniform_real_distribution<double>(0, range)(random); };
    std::vector<int32_t> map;
    const auto cost = [](const P &a, const P &b) {
        const double d = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
        return a.kind == b.kind && d <= 40000.0 ? d : -1.0;
    };
    for (int round = 0; round < 4000; ++round) {
        std::vector<P> a(random() % 7), b(random() % 7);
        const double range = 150.0 + real(900.0);
        for (P &p : a) p = { real(range), real(range), int(random() % 2) };
        for (P &p : b) p = { real(range), real(range), int(random() % 2) };
        std::vector<std::vector<double>> c(a.size(), std::vector<double>(b.size()));
        for (size_t i = 0; i < a.size(); ++i) for (size_t k = 0; k < b.size(); ++k) c[i][k] = cost(a[i], b[k]);
        std::vector<bool> taken(b.size());
        int bestPairs = 0; double best = 0.0;
        every(c, 0, taken, 0, 0.0, bestPairs, best);
        RT64::wr64SparseAssignment(uint32_t(a.size()), uint32_t(b.size()), [&](uint32_t i, uint32_t k) { return c[i][k]; }, map);
        int pairs = 0; double sum = 0.0;
        std::vector<bool> seen(b.size());
        for (size_t i = 0; i < map.size(); ++i) if (map[i] >= 0) {
            if (seen[map[i]] || c[i][map[i]] < 0) { std::cerr << "FAIL invalid pair\n"; return 1; }
            seen[map[i]] = true; ++pairs; sum += c[i][map[i]];
        }
        if (map.size() != a.size() || pairs != bestPairs || std::fabs(sum - best) > 1e-3) {
            std::cerr << "FAIL round " << round << ' ' << pairs << '/' << bestPairs << ' ' << sum << '/' << best << '\n';
            return 1;
        }
    }
    std::vector<P> a(200), b(200);
    for (P &p : a) p = { real(4000), real(4000), 0 };
    for (P &p : b) p = { real(4000), real(4000), 0 };
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i)
        RT64::wr64SparseAssignment(200, 200, [&](uint32_t i, uint32_t k) { return cost(a[i], b[k]); }, map);
    std::cout << "PASS, 200 droplets in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 20 << " ms\n";
}
