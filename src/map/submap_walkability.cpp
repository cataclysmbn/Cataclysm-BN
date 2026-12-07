#include "submap_walkability.h"

#include "game_constants.h"
#include "mapdata.h"

#include <vector>

namespace {

auto tile_walkable(const submap& sm, const point_sm_ms& p) -> bool {
    // Mirrors map::move_cost_ter_furn.
    const auto tercost = sm.get_ter(p).obj().movecost;
    const auto furncost = sm.get_furn(p).obj().movecost;
    return tercost != 0 && furncost >= 0 && tercost + furncost > 0;
}

} // namespace

namespace submap_walkability {

auto crossable_boundary(const submap& from, const submap& to, const point& step) -> bool {
    static_assert(SEEX == SEEY);
    for (int i = 0; i < SEEX; ++i) {
        const auto exit =
            step.x != 0 ? point_sm_ms(step.x > 0 ? SEEX - 1 : 0, i)
                        : point_sm_ms(i, step.y > 0 ? SEEY - 1 : 0);
        const auto entry =
            step.x != 0 ? point_sm_ms(SEEX - 1 - exit.x(), i) : point_sm_ms(i, SEEY - 1 - exit.y());
        if (tile_walkable(from, exit) && tile_walkable(to, entry)) { return true; }
    }
    return false;
}

auto grid_reachability::at(const point& submap) const -> const std::bitset<SEEX * SEEY>& {
    static const auto empty = std::bitset<SEEX * SEEY>{};
    if (submap.x < 0 || submap.y < 0 || submap.x >= size.x || submap.y >= size.y) { return empty; }
    return submaps[submap.y * size.x + submap.x];
}

auto grid_reachability::sealed(const tripoint_abs_sm& pos) const -> bool {
    const auto local = point(pos.x() - begin.x(), pos.y() - begin.y());
    const auto inside =
        pos.z() == begin.z() && local.x >= 0 && local.y >= 0 && local.x < size.x
        && local.y < size.y;
    return inside && at(local).none();
}

namespace {

auto walkability_grid(
    const submap_lookup& lookup, const tripoint_abs_sm& grid_begin, const point& grid_size)
    -> std::vector<std::bitset<SEEX * SEEY>> {
    auto grid = std::vector<std::bitset<SEEX * SEEY>>(
        static_cast<std::size_t>(grid_size.x) * grid_size.y);
    for (int sy = 0; sy < grid_size.y; ++sy) {
        for (int sx = 0; sx < grid_size.x; ++sx) {
            const auto* const sm = lookup(grid_begin + tripoint_rel_sm(sx, sy, 0));
            if (sm == nullptr) {
                grid[sy * grid_size.x + sx].set();
                continue;
            }
            for (int y = 0; y < SEEY; ++y) {
                for (int x = 0; x < SEEX; ++x) {
                    if (tile_walkable(*sm, point_sm_ms(x, y))) {
                        grid[sy * grid_size.x + sx].set(y * SEEX + x);
                    }
                }
            }
        }
    }
    return grid;
}

} // namespace

auto reachable_from_grid_edge(
    const submap_lookup& lookup, const tripoint_abs_sm& grid_begin, const point& grid_size)
    -> grid_reachability {
    const auto walkable = walkability_grid(lookup, grid_begin, grid_size);

    const auto tile_width = grid_size.x * SEEX;
    const auto tile_height = grid_size.y * SEEY;
    auto visited = std::vector<char>(static_cast<std::size_t>(tile_width) * tile_height, 0);
    auto queue = std::vector<int>{};
    // Takes whole-grid tile coordinates.
    const auto visit = [&](const int x, const int y) {
        if (x < 0 || x >= tile_width || y < 0 || y >= tile_height) { return; }
        const auto index = y * tile_width + x;
        const auto& sm = walkable[(y / SEEY) * grid_size.x + x / SEEX];
        if (visited[index] || !sm.test((y % SEEY) * SEEX + x % SEEX)) { return; }
        visited[index] = 1;
        queue.push_back(index);
    };

    for (int x = 0; x < tile_width; ++x) {
        visit(x, 0);
        visit(x, tile_height - 1);
    }
    for (int y = 0; y < tile_height; ++y) {
        visit(0, y);
        visit(tile_width - 1, y);
    }

    while (!queue.empty()) {
        const auto x = queue.back() % tile_width;
        const auto y = queue.back() / tile_width;
        queue.pop_back();
        visit(x + 1, y);
        visit(x - 1, y);
        visit(x, y + 1);
        visit(x, y - 1);
    }

    auto result = grid_reachability{};
    result.begin = grid_begin;
    result.size = grid_size;
    result.submaps.resize(walkable.size());
    for (int sy = 0; sy < grid_size.y; ++sy) {
        for (int sx = 0; sx < grid_size.x; ++sx) {
            auto& out = result.submaps[sy * grid_size.x + sx];
            for (int y = 0; y < SEEY; ++y) {
                for (int x = 0; x < SEEX; ++x) {
                    const std::size_t tile_index =
                        static_cast<std::size_t>(sy * SEEY + y) * tile_width + (sx * SEEX + x);
                    if (visited[tile_index]) { out.set(y * SEEX + x); }
                }
            }
        }
    }
    return result;
}

} // namespace submap_walkability
