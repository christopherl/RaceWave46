#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace RT64 {
    // Pairs current with previous items one to one: as many pairs as possible,
    // then the smallest total cost. cost(row, column) is negative for a pair
    // that must not form. Items out of each other's reach cannot influence one
    // another, so every connected cluster is solved on its own.
    template <typename Cost> void wr64SparseAssignment(uint32_t rows, uint32_t columns, Cost &&cost, std::vector<int32_t> &rowToColumn) {
        constexpr uint32_t None = UINT32_MAX;
        constexpr double Unmatched = 1000000000.0, Forbidden = 1000000000000.0;
        constexpr double Infinity = std::numeric_limits<double>::infinity();
        rowToColumn.assign(rows, -1);
        if (rows == 0 || columns == 0) return;

        thread_local std::vector<double> costs, rowPotential, columnPotential, minimum;
        thread_local std::vector<uint32_t> parent, rowOrder, columnOrder, columnRow, previousColumn;
        thread_local std::vector<uint8_t> used;
        costs.resize(size_t(rows) * columns);
        parent.resize(size_t(rows) + columns);
        for (uint32_t i = 0; i < parent.size(); ++i) parent[i] = i;
        const auto root = [&](uint32_t i) {
            while (parent[i] != i) i = parent[i] = parent[parent[i]];
            return i;
        };
        for (uint32_t row = 0; row < rows; ++row) for (uint32_t column = 0; column < columns; ++column) {
            const double value = cost(row, column);
            costs[size_t(row) * columns + column] = value;
            if (value < 0.0) continue;
            const uint32_t a = root(row), b = root(rows + column);
            if (a != b) parent[std::max(a, b)] = std::min(a, b);
        }

        // Items of one cluster become neighbours, in their original order.
        const auto sorted = [&](std::vector<uint32_t> &order, uint32_t count, uint32_t first) {
            order.resize(count);
            for (uint32_t i = 0; i < count; ++i) { order[i] = i; root(first + i); }
            std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return root(first + a) < root(first + b); });
        };
        sorted(rowOrder, rows, 0);
        sorted(columnOrder, columns, rows);

        for (uint32_t rowBegin = 0, columnBegin = 0; rowBegin < rows;) {
            const uint32_t cluster = root(rowOrder[rowBegin]);
            uint32_t rowEnd = rowBegin;
            while (rowEnd < rows && root(rowOrder[rowEnd]) == cluster) ++rowEnd;
            while (columnBegin < columns && root(rows + columnOrder[columnBegin]) < cluster) ++columnBegin;
            uint32_t columnEnd = columnBegin;
            while (columnEnd < columns && root(rows + columnOrder[columnEnd]) == cluster) ++columnEnd;
            const uint32_t n = rowEnd - rowBegin, real = columnEnd - columnBegin;
            if (n == 1 && real == 1) rowToColumn[rowOrder[rowBegin]] = int32_t(columnOrder[columnBegin]);
            else if (real > 0) {
                // Shortest augmenting paths; the extra columns leave rows unpaired.
                const uint32_t m = real + n;
                rowPotential.assign(n + 1, 0.0);
                columnPotential.assign(m + 1, 0.0);
                columnRow.assign(m + 1, 0);
                previousColumn.assign(m + 1, 0);
                for (uint32_t row = 1; row <= n; ++row) {
                    minimum.assign(m + 1, Infinity);
                    used.assign(m + 1, 0);
                    columnRow[0] = row;
                    uint32_t at = 0;
                    do {
                        used[at] = 1;
                        const uint32_t current = columnRow[at];
                        const double *line = &costs[size_t(rowOrder[rowBegin + current - 1]) * columns];
                        double delta = Infinity;
                        uint32_t next = None;
                        for (uint32_t column = 1; column <= m; ++column) {
                            if (used[column]) continue;
                            double value = Unmatched;
                            if (column <= real) {
                                value = line[columnOrder[columnBegin + column - 1]];
                                if (value < 0.0) value = Forbidden;
                            }
                            value -= rowPotential[current] + columnPotential[column];
                            if (value < minimum[column]) { minimum[column] = value; previousColumn[column] = at; }
                            if (minimum[column] < delta) { delta = minimum[column]; next = column; }
                        }
                        for (uint32_t column = 0; column <= m; ++column) {
                            if (used[column]) { rowPotential[columnRow[column]] += delta; columnPotential[column] -= delta; }
                            else minimum[column] -= delta;
                        }
                        at = next;
                    } while (columnRow[at] != 0);
                    do {
                        const uint32_t before = previousColumn[at];
                        columnRow[at] = columnRow[before];
                        at = before;
                    } while (at != 0);
                }
                for (uint32_t column = 1; column <= real; ++column) {
                    if (columnRow[column] == 0) continue;
                    const uint32_t row = rowOrder[rowBegin + columnRow[column] - 1], previous = columnOrder[columnBegin + column - 1];
                    if (costs[size_t(row) * columns + previous] >= 0.0) rowToColumn[row] = int32_t(previous);
                }
            }
            rowBegin = rowEnd;
            columnBegin = columnEnd;
        }
    }
}
