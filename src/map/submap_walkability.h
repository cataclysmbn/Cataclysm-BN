#pragma once
#ifndef CATA_SRC_MAP_SUBMAP_WALKABILITY_H
#    define CATA_SRC_MAP_SUBMAP_WALKABILITY_H

#    include "coordinates.h"
#    include "point.h"
#    include "submap.h"

#    include <bitset>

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

/// Neighboring submaps for reachability seeding. A missing neighbor is
/// treated as permissively open.
struct reachability_neighbors {
    const submap* west = nullptr;
    const submap* east = nullptr;
    const submap* north = nullptr;
    const submap* south = nullptr;
};

/// Tiles reachable from the submap boundary through walkable tiles, seeded
/// from open boundary pairs with the given neighbors. Used to keep horde
/// population from materializing inside pockets sealed off by walls.
auto perimeter_reachable(const submap& sm, const reachability_neighbors& neighbors)
    -> std::bitset<SEEX * SEEY>;

} // namespace submap_walkability

#endif // CATA_SRC_MAP_SUBMAP_WALKABILITY_H
