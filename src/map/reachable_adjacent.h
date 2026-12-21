#pragma once

#include "coordinates.h"
#include "legacy_pathfinding.h"

#include <unordered_set>

class map;

struct reachable_adjacent_options {
    tripoint_abs_ms from;
    /// Tiles to stand next to, as route_adjacent does.
    const std::unordered_set<tripoint_abs_ms>& targets;
    const pathfinding_settings& settings;
};

/// Returns the targets that a walk from `from` can stand next to.
/// One search with the rules of map::route covers every target. Creatures do not block the walk.
auto reachable_adjacent(const map& here, const reachable_adjacent_options& o)
    -> std::unordered_set<tripoint_abs_ms>;
