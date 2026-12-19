#include "catch/catch.hpp"
#include "map/shift_cache.h"

#include <vector>

namespace {

constexpr auto size_x = 9;
constexpr auto size_y = 12;

template <typename T> auto make_grid() -> std::vector<T> {
    auto grid = std::vector<T>(size_x * size_y);
    for (auto i = 0; i < size_x * size_y; ++i) {
        grid[i] = static_cast<T>(i % 3 == 0 ? 0 : 1 + i % 90);
    }
    return grid;
}

/// Copies every cell into a fresh grid, as the old scratch-buffer shift did.
template <typename T>
auto reference_shift(const std::vector<T>& src, const cata::flat_cache_shift_options<T>& o)
    -> std::vector<T> {
    auto dst = std::vector<T>(src.size(), o.fill);
    for (auto x = 0; x < o.size_x; ++x) {
        for (auto y = 0; y < o.size_y; ++y) {
            const auto sx = x + o.source_x;
            const auto sy = y + o.source_y;
            if (sx >= 0 && sx < o.size_x && sy >= 0 && sy < o.size_y) {
                dst[x * o.size_y + y] = src[sx * o.size_y + sy];
            }
        }
    }
    return dst;
}

} // namespace

/// Checks the in-place shift against a cell-by-cell reference for every axial, diagonal and
/// reverse direction, and for shifts that leave no source cell. vector<bool> is included because
/// its proxy iterators take a different copy path. The grid is not square, so swapped axes fail.
TEMPLATE_TEST_CASE("shift_flat_cache_matches_reference", "[map][shift]", float, char, short, bool) {
    const auto [dx, dy] = GENERATE(table<int, int>({
        {0, 0},
        {1, 0},
        {-1, 0},
        {0, 1},
        {0, -1},
        {1, 1},
        {-1, -1},
        {1, -1},
        {-1, 1},
        {3, 0},
        {0, 4},
        {-3, -4},
        {size_x, 0},
        {0, -size_y},
        {-size_x, size_y},
    }));
    CAPTURE(dx, dy);
    const auto o = cata::flat_cache_shift_options<TestType>{
        .size_x = size_x,
        .size_y = size_y,
        .source_x = dx,
        .source_y = dy,
        .fill = static_cast<TestType>(-1),
    };
    const auto src = make_grid<TestType>();
    auto shifted = src;
    cata::shift_flat_cache(shifted, o);
    CHECK(shifted == reference_shift(src, o));
}
