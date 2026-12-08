#pragma once

#include "coordinates.h"

#include <vector>

class avatar;

auto avatar_knows_travel_destination(const avatar& you, const tripoint_bub_ms& p) -> bool;
auto should_draw_travel_line_overlay(bool target_line, bool target_known) -> bool;

/// Returns the route for "Travel to" an item or a looked-at tile. The route stops one step before
/// @p target. If no route reaches @p target, the route goes to the closest reachable tile next to
/// it. This happens when you grab something: you cannot drag it onto a counter.
/// Returns an empty route when you stand next to @p target or cannot get next to it.
auto route_next_to(const avatar& you, const tripoint_bub_ms& target)
    -> std::vector<tripoint_bub_ms>;
