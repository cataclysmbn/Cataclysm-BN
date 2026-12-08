#include "travel/travel_destination.h"

#include "activity_handlers.h"
#include "avatar.h"
#include "coordinates.h"
#include "map/map.h"

auto avatar_knows_travel_destination(const avatar& you, const tripoint_bub_ms& p) -> bool {
    return you.sees(p) || you.has_memorized_tile_for_autodrive(bub_to_abs(p));
}

auto should_draw_travel_line_overlay(const bool target_line, const bool target_known) -> bool {
    return !target_line || target_known;
}

auto route_next_to(const avatar& you, const tripoint_bub_ms& target)
    -> std::vector<tripoint_bub_ms> {
    auto route = get_map().route(
        you.bub_pos(), target, you.get_legacy_pathfinding_settings(), you.get_legacy_path_avoid());
    if (route.size() > 1) {
        route.pop_back();
        return route;
    }
    if (!route.empty() || square_dist(you.bub_pos(), target) <= 1) { return {}; }
    return route_adjacent(you, target);
}
