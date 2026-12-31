#pragma once

#include <algorithm>
#include <cstdlib>
#include <ranges>

namespace cata {

/// Grid layout and shift of a flat x-major cache (`idx = x * size_y + y`).
template <typename T> struct flat_cache_shift_options {
    int size_x = 0;
    int size_y = 0;
    /// Destination (x, y) takes source (x + source_x, y + source_y).
    int source_x = 0;
    int source_y = 0;
    /// Value for cells whose source is outside the grid.
    T fill{};
};

/// Shifts `cache` in place with one overlapping move, then fills the uncovered bands.
/// Every in-bounds copy has the same linear offset, so one move covers all axial and diagonal
/// shifts. Cells that the move wraps across a row boundary are in the y band and get the fill
/// value.
template <typename Cache>
auto shift_flat_cache(
    Cache& cache, const flat_cache_shift_options<std::ranges::range_value_t<Cache>>& o) -> void {
    const auto first = std::ranges::begin(cache);
    const auto n = o.size_x * o.size_y;
    const auto all = first + n;
    if (std::abs(o.source_x) >= o.size_x || std::abs(o.source_y) >= o.size_y) {
        std::fill(first, all, o.fill);
        return;
    }

    const auto offset = o.source_x * o.size_y + o.source_y;
    if (offset > 0) {
        std::copy(first + offset, all, first);
    } else if (offset < 0) {
        std::copy_backward(first, all + offset, all);
    }

    const auto x_begin = o.source_x < 0 ? -o.source_x : 0;
    const auto x_end = o.size_x - std::max(o.source_x, 0);
    std::fill(first, first + x_begin * o.size_y, o.fill);
    std::fill(first + x_end * o.size_y, all, o.fill);
    if (o.source_y == 0) { return; }

    const auto band = std::abs(o.source_y);
    const auto band_y = o.source_y > 0 ? o.size_y - band : 0;
    for (auto x = x_begin; x < x_end; ++x) {
        std::fill_n(first + x * o.size_y + band_y, band, o.fill);
    }
}

} // namespace cata
