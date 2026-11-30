#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "map_helpers.h"
#include "monster.h"
#include "mtype.h"
#include "pathfinding.h"
#include "state_helpers.h"
#include "trap.h"
#include "type_id.h"

#include <cmath>
#include <set>
#include <vector>

// These tests pin the link between the per-step hazard checks in
// monster::will_move_to() (monmove.cpp) and route planning: a monster that
// refuses to step on sharp terrain or traps must not get a planned route
// through them either, or it stalls in front of the hazard instead of
// detouring. mon_dog is used because it has PATH_AVOID_DANGER_1 and SEES and
// is not tiny, so its hazard derivation reacts to friendly status and to
// runtime monster_flags (the mechanism training level_flags use).
static const mtype_id mon_dog("mon_dog");

/// Builds a vertical wall of sharp rose shrubs at x = wall_x, from y_wall to
/// y_wall + wall_height - 1, leaving a grass gap at y_gap when >= 0, then
/// clears cached pathfinding state so the routes below are computed fresh.
static void build_sharp_wall(map& here, int wall_x, int y_wall, int wall_height, int y_gap) {
    for (int y = y_wall; y < y_wall + wall_height; ++y) {
        if (y != y_gap) { here.ter_set(tripoint_bub_ms(wall_x, y, 0), ter_id("t_shrub_rose")); }
    }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();
}

/// True if any tile of the route carries the SHARP map flag.
static auto route_steps_on_sharp(map& here, const std::vector<tripoint_bub_ms>& route) -> bool {
    for (const tripoint_bub_ms& p : route) {
        if (here.has_flag("SHARP", p)) { return true; }
    }
    return false;
}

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

/// Checks that a tamed dog gets an actual detour around a shrub wall with a
/// gap, on both the new and the legacy pathfinder, instead of a route that
/// would be rejected step by step.
TEST_CASE("pet routes go around sharp terrain instead of through it", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    monster& mon = spawn_test_monster(mon_dog.str(), tripoint_bub_ms(54, 52, 0));
    mon.make_pet();

    const tripoint_bub_ms start(54, 52, 0);
    const tripoint_bub_ms dest(46, 52, 0);

    // Wall of rose bushes between start and dest, with one grass gap off the
    // direct line, so the route has to detour through it.
    build_sharp_wall(here, 50, 46, 13, 50);
    const auto pair = mon.get_pathfinding_pair();
    const auto route = Pathfinding::route(start, dest, pair.first, pair.second);
    REQUIRE_FALSE(route.empty());
    CHECK_FALSE(route_steps_on_sharp(here, route));

    SECTION("legacy route avoids the shrubs as well") {
        const auto legacy_route =
            here.route(start, dest, mon.get_legacy_pathfinding_settings_avoiding_hazards());
        REQUIRE_FALSE(legacy_route.empty());
        CHECK_FALSE(route_steps_on_sharp(here, legacy_route));
    }
}

/// Characterizes the unchanged behavior for hostiles: a dog attacking the
/// player still plans straight through a shrub wall, while the same dog as
/// a pet detours around it.
TEST_CASE("hostile monster keeps its route through sharp terrain", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    monster& mon = spawn_test_monster(mon_dog.str(), tripoint_bub_ms(54, 52, 0));
    mon.anger = 100;
    mon.aggro_character = true;
    REQUIRE(mon.attitude(&get_avatar()) == MATT_ATTACK);

    const tripoint_bub_ms start(54, 52, 0);
    const tripoint_bub_ms dest(46, 52, 0);

    // Solid wall of rose bushes between start and dest: an attacking monster
    // plans straight through it, and the route uses the shrubs.
    build_sharp_wall(here, 50, 40, 25, -1);
    const auto pair = mon.get_pathfinding_pair();
    const auto route = Pathfinding::route(start, dest, pair.first, pair.second);
    REQUIRE_FALSE(route.empty());
    CHECK(route_steps_on_sharp(here, route));
    // The pet counterpart detours around the wall instead of through it.
    mon.make_pet();
    const auto pet_route =
        Pathfinding::route(start, dest, mon.get_pathfinding_pair().first, pair.second);
    REQUIRE_FALSE(pet_route.empty());
    CHECK_FALSE(route_steps_on_sharp(here, pet_route));
}

/// Checks that a runtime PATH_AVOID_DANGER_2 flag (the mechanism pet training
/// level_flags use) also removes traps from route planning: the route takes
/// the free gap in a beartrap row instead of walking over the traps.
TEST_CASE(
    "pet with runtime PATH_AVOID_DANGER_2 routes around bear traps", "[monster][pathfinding]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    monster& mon = spawn_test_monster(mon_dog.str(), tripoint_bub_ms(54, 52, 0));
    mon.make_pet();
    mon.monster_flags.insert(MF_AVOID_DANGER_2);

    const tripoint_bub_ms start(54, 52, 0);
    const tripoint_bub_ms dest(46, 52, 0);

    // Row of bear traps between start and dest, with one free gap off the
    // direct line, so the route has to detour through it.
    for (int y = 46; y < 59; ++y) {
        if (y != 50) { here.trap_set(tripoint_bub_ms(50, y, 0), trap_id("tr_beartrap")); }
    }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();

    const auto pair = mon.get_pathfinding_pair();
    const auto route = Pathfinding::route(start, dest, pair.first, pair.second);
    REQUIRE_FALSE(route.empty());
    bool steps_on_trap = false;
    for (const tripoint_bub_ms& p : route) {
        if (!here.tr_at(p).is_benign()) { steps_on_trap = true; }
    }
    CHECK_FALSE(steps_on_trap);
}


/// Checks the full follow loop through monster::move(): a tamed dog separated
/// from the player by a 6-tile rose bush wall must actually walk around it to
/// the player. This covers the route-request bookkeeping (a pending
/// repath_requested must survive greedy steps until the monster is blocked),
/// not just the route planning itself.
TEST_CASE("tamed pet walks around a shrub wall to follow the player", "[monster][pathfinding]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    // Place the player first so the map window does not shift afterwards.
    get_avatar().setpos(tripoint_bub_ms(53, 51, 0));
    for (int y = 49; y <= 54; ++y) {
        here.ter_set(tripoint_bub_ms(50, y, 0), ter_id("t_shrub_rose"));
    }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);

    monster& mon = spawn_test_monster(mon_dog.str(), tripoint_bub_ms(48, 51, 0));
    mon.make_pet();

    bool stepped_on_sharp = false;
    bool reached_player = false;
    for (int i = 0; i < 60; ++i) {
        mon.set_moves(200);
        mon.move();
        if (here.has_flag("SHARP", mon.bub_pos())) { stepped_on_sharp = true; }
        if (rl_dist(mon.bub_pos(), get_avatar().bub_pos()) <= 2) { reached_player = true; }
        // The game clears the pathfinding cache every turn.
        Pathfinding::clear_d_maps();
        calendar::turn += 1_turns;
    }

    CHECK_FALSE(stepped_on_sharp);
    CHECK(reached_player);
}
