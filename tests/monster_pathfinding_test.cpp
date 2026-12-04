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


namespace {

struct follow_options {
    /// Terrain or furniture of the wall between pet and player, null id to skip.
    ter_id wall_ter = t_null;
    furn_id wall_furn = f_null;
    /// Whether the pet starts inside a rose shrub of its own, touching the wall.
    bool start_in_shrub = false;
};

struct follow_result {
    bool stepped_into_wall = false;
    bool reached_player = false;
};

/// Runs a tamed dog through monster::move() with a 6-tile wall between it and
/// the player. Positions are relative to where the player really ends up,
/// because avatar::setpos can shift the map window.
auto follow_player_past_wall(const follow_options& opts) -> follow_result {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);
    build_test_map(ter_id("t_grass"));
    map& here = get_map();
    get_avatar().setpos(tripoint_bub_ms(53, 51, 0));
    const auto player_pos = get_avatar().bub_pos();
    // The shift can load new submaps with wild monsters, which would distract the pet.
    clear_creatures();
    const auto start = player_pos + point(-5, 0);
    const auto wall_x = player_pos.x() - (opts.start_in_shrub ? 4 : 3);

    monster& mon = spawn_test_monster(mon_dog.str(), start);
    mon.make_pet();
    for (int y = player_pos.y() - 2; y <= player_pos.y() + 3; ++y) {
        const auto p = tripoint_bub_ms(wall_x, y, 0);
        if (opts.wall_ter != t_null) { here.ter_set(p, opts.wall_ter); }
        if (opts.wall_furn != f_null) { here.furn_set(p, opts.wall_furn); }
    }
    if (opts.start_in_shrub) { here.ter_set(start, ter_id("t_shrub_rose")); }
    here.invalidate_map_cache(0);
    here.build_map_cache(0, true);
    Pathfinding::clear_d_maps();
    Pathfinding::mark_dirty_z_cache();
    g->clear_turn_los_blocker_cache();

    auto result = follow_result{};
    for (int i = 0; i < 60 && !result.reached_player; ++i) {
        mon.set_moves(200);
        mon.move();
        const auto pos = mon.bub_pos();
        if (pos.x() == wall_x && pos.y() >= player_pos.y() - 2 && pos.y() <= player_pos.y() + 3) {
            result.stepped_into_wall = true;
        }
        result.reached_player = pos.x() > wall_x && rl_dist(pos, player_pos) <= 2;
        // The game clears the pathfinding and line of sight caches every turn.
        Pathfinding::clear_d_maps();
        g->clear_turn_los_blocker_cache();
        calendar::turn += 1_turns;
    }
    return result;
}

} // namespace

/// Checks the full follow loop: a tamed dog separated from the player by a rose
/// bush wall must actually walk around it. This covers the route-request
/// bookkeeping (a pending repath_requested must survive greedy steps until the
/// monster is blocked), not just the route planning itself.
TEST_CASE("tamed pet walks around a shrub wall to follow the player", "[monster][pathfinding]") {
    const auto result = follow_player_past_wall({.wall_ter = ter_id("t_shrub_rose")});
    CHECK_FALSE(result.stepped_into_wall);
    CHECK(result.reached_player);
}

/// Sharp furniture is refused by will_move_to() just like sharp terrain, so the
/// same follow loop must also get the dog around a wall of metal wreckage.
TEST_CASE("tamed pet walks around sharp furniture to follow the player", "[monster][pathfinding]") {
    const auto result = follow_player_past_wall({.wall_furn = furn_id("f_wreckage")});
    CHECK_FALSE(result.stepped_into_wall);
    CHECK(result.reached_player);
}

/// A dog standing in a shrub that also touches the wall has no greedy step
/// toward the player. It can only leave through a route starting on its own
/// sharp tile, so this checks that such a route exists and is followed.
TEST_CASE("tamed pet inside a shrub finds its way out to the player", "[monster][pathfinding]") {
    const auto result = follow_player_past_wall(
        {.wall_ter = ter_id("t_shrub_rose"), .start_in_shrub = true});
    CHECK_FALSE(result.stepped_into_wall);
    CHECK(result.reached_player);
}

/// Route-level check for the two cases above that does not depend on random
/// stumbling: a dog standing in a shrub still gets a route on both pathfinders,
/// and that route goes through the gap in a metal wreckage wall.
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
