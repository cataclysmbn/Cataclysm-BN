#pragma once
#ifndef CATA_SRC_MAP_SUBMAP_WALKABILITY_H
#    define CATA_SRC_MAP_SUBMAP_WALKABILITY_H

#    include "coordinates.h"
#    include "math/point.h"
#    include "submap.h"

#    include <bitset>
#    include <functional>
#    include <vector>

/// Horde blobs move and spawn at submap resolution. This namespace answers the
/// tile-level questions a blob must respect, computed on demand from live submap
/// data, so player-built walls and other real obstacles are honored without any
/// cached state.
namespace submap_walkability {

/// Whether a monster could traverse the tile at blob resolution: passable
/// terrain and no blocking furniture. Vehicles are not considered.
auto tile_walkable(const submap& sm, const point_sm_ms& p) -> bool;

/// Whether the vertical boundary between two horizontally adjacent submaps
/// (west has the lower x) can be crossed anywhere: at least one pair of
/// adjacent tiles across the boundary must be walkable on both sides.
auto crossable_vertical_boundary(const submap& west, const submap& east) -> bool;

/// Same as crossable_vertical_boundary, for vertically adjacent submaps
/// (north has the lower y).
auto crossable_horizontal_boundary(const submap& north, const submap& south) -> bool;

/// Resolves the submap at a grid position. Returning nullptr means the submap
/// is not in memory (e.g. unexplored); such positions are treated as open.
using submap_lookup = std::function<auto(const tripoint_abs_sm&)->const submap*>;

/// Per-submap reachability for a rectangular grid of submaps, row-major.
struct grid_reachability {
    /// Absolute position of the first submap of the grid.
    tripoint_abs_sm begin;
    point size;
    std::vector<std::bitset<SEEX * SEEY>> submaps;

    /// Reachability of the submap at the given grid-local position.
    auto at(const point& submap) const -> const std::bitset<SEEX * SEEY>&;

    /// Whether the submap lies in the grid and none of its tiles are reachable,
    /// i.e. it is wholly behind walls. Unknown submaps outside the grid are not.
    auto sealed(const tripoint_abs_sm& pos) const -> bool;
};

/// Tiles reachable from the outer edge of a submap grid through walkable
/// tiles, seeded from the grid boundary.  Player compounds usually straddle
/// submap boundaries, so reachability must be computed across the whole grid:
/// seeding per submap would treat the interior boundary pairs of a straddling
/// compound as perimeter and flood its courtyard.  Horde population may only
/// materialize on reachable tiles, which keeps it out of pockets sealed off
/// from the world outside the grid.
auto reachable_from_grid_edge(
    const submap_lookup& lookup, const tripoint_abs_sm& grid_begin, const point& grid_size)
    -> grid_reachability;

} // namespace submap_walkability

#endif // CATA_SRC_MAP_SUBMAP_WALKABILITY_H_
