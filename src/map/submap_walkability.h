#pragma once
#ifndef CATA_SRC_MAP_SUBMAP_WALKABILITY_H
#    define CATA_SRC_MAP_SUBMAP_WALKABILITY_H

#    include "coordinates.h"
#    include "math/point.h"
#    include "submap.h"

#    include <bitset>
#    include <functional>
#    include <vector>

/// Wall checks for hordes, read from live submap terrain and furniture. Vehicles are ignored.
namespace submap_walkability {

/// Whether any walkable tile pair joins `from` to its orthogonal neighbour `to`.
auto crossable_boundary(const submap& from, const submap& to, const point& step) -> bool;

/// A nullptr result (submap not in memory) is treated as open.
using submap_lookup = std::function<auto(const tripoint_abs_sm&)->const submap*>;

struct grid_reachability {
    tripoint_abs_sm begin;
    point size;
    /// Row-major.
    std::vector<std::bitset<SEEX * SEEY>> submaps;

    auto at(const point& submap) const -> const std::bitset<SEEX * SEEY>&;

    /// Whether the submap is in the grid and wholly unreachable.
    auto sealed(const tripoint_abs_sm& pos) const -> bool;
};

/// Tiles connected to the outer edge of the grid through walkable tiles.
auto reachable_from_grid_edge(
    const submap_lookup& lookup, const tripoint_abs_sm& grid_begin, const point& grid_size)
    -> grid_reachability;

} // namespace submap_walkability

#endif // CATA_SRC_MAP_SUBMAP_WALKABILITY_H
