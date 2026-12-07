#include "submap_walkability.h"

#include "game_constants.h"
#include "mapdata.h"

#include <vector>

namespace submap_walkability {

auto tile_walkable(const submap& sm, const point_sm_ms& p) -> bool {
    // Mirrors map::move_cost_ter_furn: terrain move cost is the base, furniture
    // cost is an additive modifier (negative blocks).
    const auto tercost = sm.get_ter(p).obj().movecost;
    if (tercost == 0) { return false; }

    const auto furncost = sm.get_furn(p).obj().movecost;
    if (furncost < 0) { return false; }

    return tercost + furncost > 0;
}

auto crossable_vertical_boundary(const submap& west, const submap& east) -> bool {
    for (int y = 0; y < SEEY; ++y) {
        if (tile_walkable(west, point_sm_ms(SEEX - 1, y))
            && tile_walkable(east, point_sm_ms(0, y))) {
            return true;
        }
    }
    return false;
}

auto crossable_horizontal_boundary(const submap& north, const submap& south) -> bool {
    for (int x = 0; x < SEEX; ++x) {
        if (tile_walkable(north, point_sm_ms(x, SEEY - 1))
            && tile_walkable(south, point_sm_ms(x, 0))) {
            return true;
        }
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

/// Walkability of every tile of the grid, row-major by submap, resolved once
/// up front so the flood fill does not repeat per-tile lookups.  Submaps that
/// are not in memory are treated as fully walkable, matching the permissive
/// treatment of unexplored terrain elsewhere.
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
    // Tile walkability in whole-grid coordinates.
    const auto tile_open = [&](const int x, const int y) {
        const auto sx = x / SEEX;
        const auto sy = y / SEEY;
        return walkable[sy * grid_size.x + sx].test((y % SEEY) * SEEX + x % SEEX);
    };

    auto visited = std::vector<char>(static_cast<std::size_t>(tile_width) * tile_height, 0);
    auto queue = std::vector<int>{};
    const auto visit = [&](const int x, const int y) {
        const auto index = static_cast<std::size_t>(y) * tile_width + x;
        if (visited[index]) { return; }
        visited[index] = 1;
        queue.push_back(static_cast<int>(index));
    };

    // Seed from walkable tiles on the grid's outer boundary: the area beyond it
    // is outside the loaded grid, so any tile not flooded from there sits in a
    // pocket sealed off from the outside world.  A wall on the boundary does
    // not seed anything behind it - the area beyond the wall is unreachable
    // without smashing through, which blob population cannot do.
    for (int x = 0; x < tile_width; ++x) {
        if (tile_open(x, 0)) { visit(x, 0); }
        if (tile_open(x, tile_height - 1)) { visit(x, tile_height - 1); }
    }
    for (int y = 0; y < tile_height; ++y) {
        if (tile_open(0, y)) { visit(0, y); }
        if (tile_open(tile_width - 1, y)) { visit(tile_width - 1, y); }
    }

    // Flood fill over walkable tiles, 4-connected.
    while (!queue.empty()) {
        const auto index = queue.back();
        queue.pop_back();
        const auto x = index % tile_width;
        const auto y = index / tile_width;
        const auto spread = [&](const int dx, const int dy) {
            const auto nx = x + dx;
            const auto ny = y + dy;
            if (nx < 0 || nx >= tile_width || ny < 0 || ny >= tile_height) { return; }
            if (!tile_open(nx, ny)) { return; }
            visit(nx, ny);
        };
        spread(1, 0);
        spread(-1, 0);
        spread(0, 1);
        spread(0, -1);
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
