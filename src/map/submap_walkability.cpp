#include "submap_walkability.h"

#include "game_constants.h"
#include "mapdata.h"

#include <vector>

namespace submap_walkability {

auto tile_walkable(const submap& sm, const point_sm_ms& p) -> bool {
    // Mirrors map::move_cost_ter_furn: terrain move cost is the base, furniture
    // cost is an additive modifier (negative blocks).
    const int tercost = sm.get_ter(p).obj().movecost;
    if (tercost == 0) { return false; }

    const int furncost = sm.get_furn(p).obj().movecost;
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

auto perimeter_reachable(const submap& sm, const reachability_neighbors& neighbors)
    -> std::bitset<SEEX * SEEY> {
    std::bitset<SEEX * SEEY> reachable;
    std::vector<point_sm_ms> queue;

    const auto seed = [&](const point_sm_ms& p) {
        if (!tile_walkable(sm, p)) { return; }
        const auto index = p.y() * SEEX + p.x();
        if (!reachable.test(index)) {
            reachable.set(index);
            queue.push_back(p);
        }
    };

    // Seed from boundary tiles whose counterpart in the neighboring submap is
    // walkable; a neighbor missing from memory is assumed open.
    for (int y = 0; y < SEEY; ++y) {
        if (neighbors.west == nullptr || tile_walkable(*neighbors.west, point_sm_ms(SEEX - 1, y))) {
            seed(point_sm_ms(0, y));
        }
        if (neighbors.east == nullptr || tile_walkable(*neighbors.east, point_sm_ms(0, y))) {
            seed(point_sm_ms(SEEX - 1, y));
        }
    }
    for (int x = 0; x < SEEX; ++x) {
        if (neighbors.north == nullptr
            || tile_walkable(*neighbors.north, point_sm_ms(x, SEEY - 1))) {
            seed(point_sm_ms(x, 0));
        }
        if (neighbors.south == nullptr || tile_walkable(*neighbors.south, point_sm_ms(x, 0))) {
            seed(point_sm_ms(x, SEEY - 1));
        }
    }

    // Flood fill over walkable tiles, 4-connected.
    while (!queue.empty()) {
        const auto p = queue.back();
        queue.pop_back();
        const auto spread = [&](const int dx, const int dy) {
            const auto x = p.x() + dx;
            const auto y = p.y() + dy;
            if (x < 0 || x >= SEEX || y < 0 || y >= SEEY) { return; }
            seed(point_sm_ms(x, y));
        };
        spread(1, 0);
        spread(-1, 0);
        spread(0, 1);
        spread(0, -1);
    }

    return reachable;
}

} // namespace submap_walkability
