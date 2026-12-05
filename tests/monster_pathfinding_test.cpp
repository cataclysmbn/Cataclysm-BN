#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "map/legacy_pathfinding.h"
#include "map/map.h"
#include "map_helpers.h"
#include "monster.h"
#include "mtype.h"
#include "pathfinding.h"
#include "state_helpers.h"
#include "trap.h"
#include "type_id.h"

#include <algorithm>
#include <cmath>
#include <vector>

// These tests pin the link between the per-step hazard checks in
// monster::will_move_to() (monmove.cpp) and route planning: a monster that
// refuses to step on sharp terrain or traps must not get a planned route
// through them either, or it stalls in front of the hazard instead of
// detouring. mon_dog is used because it has PATH_AVOID_DANGER_1 and SEES and
// is not tiny, so its hazard derivation reacts to friendly status and to
// runtime monster_flags (the mechanism training level_flags use).
static const mtype_id mon_dog("mon_dog");

/// Checks the hazard-derived pathfinding settings directly: a tamed dog gets
/// infinite sharp-terrain cost (and trap cost only with a runtime DANGER_2
/// flag), while a dog attacking the player keeps sharp terrain pathable,
/// matching the attitude carve-out in will_move_to().
TEST_CASE("monster hazard avoidance is derived from step gating", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    monster& mon = spawn_test_monster(mon_dog.str(), tripoint_bub_ms(55, 55, 0));

    SECTION("hostile dog keeps sharp terrain pathable while attacking") {
        mon.anger = 100;
        mon.aggro_character = true;
        REQUIRE(mon.attitude(&get_avatar()) == MATT_ATTACK);
        const auto pair = mon.get_pathfinding_pair();
        CHECK(pair.first.sharp_terrain_cost == 0.0f);
        CHECK(mon.get_legacy_pathfinding_settings_avoiding_hazards().avoid_sharp == false);
    }

    SECTION("tamed dog plans around sharp terrain and keeps traps pathable") {
        mon.make_pet();
        REQUIRE(mon.attitude(&get_avatar()) == MATT_FRIEND);
        const auto pair = mon.get_pathfinding_pair();
        CHECK(std::isinf(pair.first.sharp_terrain_cost));
        // PATH_AVOID_DANGER_1 alone does not avoid traps.
        CHECK(pair.first.trap_cost == 0.0f);
        const auto legacy = mon.get_legacy_pathfinding_settings_avoiding_hazards();
        CHECK(legacy.avoid_sharp == true);
        CHECK(legacy.avoid_traps == false);
    }

    SECTION("runtime PATH_AVOID_DANGER_2 flag also plans around traps") {
        mon.make_pet();
        mon.monster_flags.insert(MF_AVOID_DANGER_2);
        const auto pair = mon.get_pathfinding_pair();
        CHECK(std::isinf(pair.first.trap_cost));
        CHECK(mon.get_legacy_pathfinding_settings_avoiding_hazards().avoid_traps == true);
    }
}

/// Checks the full follow loop: a tamed dog separated from the player by a rose
/// bush wall must actually walk around it. This covers the route-request
/// bookkeeping (a pending repath_requested must survive greedy steps until the
/// monster is blocked), not just the route planning itself.
TEST_CASE("tamed pet walks around a shrub wall to follow the player", "[monster][pathfinding]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    get_avatar().setpos(tripoint_bub_ms(53, 51, 0));
    // Positions are relative to where the player really ends up, because
    // avatar::setpos can shift the map window.
    const auto player_pos = get_avatar().bub_pos();
    // The shift can load new submaps with wild monsters, which would distract the pet.
    clear_creatures();

    monster& mon = spawn_test_monster(mon_dog.str(), player_pos + point(-5, 0));
    mon.make_pet();
    const auto wall_x = player_pos.x() - 3;
    const auto in_wall_rows = [&](const int y) {
        return y >= player_pos.y() - 2 && y <= player_pos.y() + 3;
    };
    for (int y = player_pos.y() - 2; y <= player_pos.y() + 3; ++y) {
        here.ter_set(tripoint_bub_ms(wall_x, y, 0), ter_id("t_shrub_rose"));
    }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();
    g->clear_turn_los_blocker_cache();

    bool stepped_into_wall = false;
    bool reached_player = false;
    for (int i = 0; i < 60 && !reached_player; ++i) {
        mon.set_moves(200);
        mon.move();
        const auto pos = mon.bub_pos();
        if (pos.x() == wall_x && in_wall_rows(pos.y())) { stepped_into_wall = true; }
        reached_player = pos.x() > wall_x && rl_dist(pos, player_pos) <= 2;
        // The game clears the pathfinding and line of sight caches every turn.
        Pathfinding::clear_d_maps();
        g->clear_turn_los_blocker_cache();
        calendar::turn += 1_turns;
    }
    CHECK_FALSE(stepped_into_wall);
    CHECK(reached_player);
}

/// Route-level check that does not depend on random stumbling: sharp furniture
/// is refused by will_move_to() like sharp terrain, and a dog already standing
/// in a shrub still gets a route on both pathfinders, through the gap in a
/// metal wreckage wall.
TEST_CASE("pet routes start on a sharp tile and avoid sharp furniture", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    const tripoint_bub_ms start(54, 52, 0);
    const tripoint_bub_ms dest(46, 52, 0);
    monster& mon = spawn_test_monster(mon_dog.str(), start);
    mon.make_pet();
    here.ter_set(start, ter_id("t_shrub_rose"));
    for (int y = 46; y < 59; ++y) {
        if (y != 56) { here.furn_set(tripoint_bub_ms(50, y, 0), furn_id("f_wreckage")); }
    }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();

    const auto crosses_wreckage = [&](const std::vector<tripoint_bub_ms>& route) {
        return std::ranges::any_of(route, [&](const auto& p) {
            return here.furn(p) == furn_id("f_wreckage");
        });
    };

    const auto pair = mon.get_pathfinding_pair();
    const auto route = Pathfinding::route(start, dest, pair.first, pair.second);
    REQUIRE_FALSE(route.empty());
    CHECK_FALSE(crosses_wreckage(route));

    const auto legacy_route =
        here.route(start, dest, mon.get_legacy_pathfinding_settings_avoiding_hazards());
    REQUIRE_FALSE(legacy_route.empty());
    CHECK_FALSE(crosses_wreckage(legacy_route));
}

/// Open air carries the tr_ledge trap. A flier that avoids traps (mon_mothman)
/// must still get routes across it from both pathfinders, as will_move_to()
/// ignores traps on tiles without a floor.
TEST_CASE("trap-avoiding flier routes across open air", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    const tripoint_bub_ms start(54, 52, 1);
    const tripoint_bub_ms dest(50, 52, 1);
    for (int x = 46; x <= 58; ++x) {
        for (int y = 48; y <= 56; ++y) { here.ter_set(tripoint_bub_ms(x, y, 1), t_open_air); }
    }
    here.invalidate_map_cache(1);
    here.build_map_cache(1, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();
    monster& mon = spawn_test_monster("mon_mothman", start);

    auto pair = mon.get_pathfinding_pair();
    REQUIRE(std::isinf(pair.first.trap_cost));
    // The mothman's own search range is not what is under test.
    pair.second.max_dist = INFINITY;
    CHECK_FALSE(Pathfinding::route(start, dest, pair.first, pair.second).empty());

    auto legacy = mon.get_legacy_pathfinding_settings_avoiding_hazards();
    REQUIRE(legacy.avoid_traps);
    legacy.max_dist = 100;
    legacy.max_length = 500;
    CHECK_FALSE(here.route(start, dest, legacy).empty());
}
