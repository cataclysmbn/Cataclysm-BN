#include "../src/map/map.h"
#include "avatar.h"
#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "compute/compute_backend.h"
#include "coordinates.h"
#include "game.h"
#include "game/monster_food_lure.h"
#include "game/monster_plans.h"
#include "item.h"
#include "map/lightmap.h"
#include "map_helpers.h"
#include "monster.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

namespace {

const auto player_pos = tripoint_bub_ms(60, 60, 0);
const auto lamp_pos = tripoint_bub_ms(70, 70, -2);
// The player can step next to the shaft without a map shift: both stay in the same submap.
const auto shaft = point_bub_ms(66, 60);

/// Puts a lamp in a small room two levels below ground and opens a shaft from the sky down to the
/// floor of that level. Walls around the top of the shaft hide both lower levels from the player.
auto build_unseen_levels() -> void {
    clear_all_state();
    auto& here = get_map();
    g->place_player(player_pos);
    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();

    for (const auto& pos : {lamp_pos, lamp_pos + tripoint_rel_ms::east()}) {
        here.ter_set(pos, ter_id("t_floor"));
    }
    here.add_item(lamp_pos, item::spawn("test_lamp"));

    for (const auto dx : {-1, 0, 1}) {
        for (const auto dy : {-1, 0, 1}) {
            if (dx != 0 || dy != 0) {
                here.ter_set(tripoint_bub_ms(shaft + point(dx, dy), 0), ter_id("t_wall"));
            }
        }
    }
    here.ter_set(tripoint_bub_ms(shaft, 0), ter_id("t_open_air"));
    here.ter_set(tripoint_bub_ms(shaft, -1), ter_id("t_open_air"));
    here.ter_set(tripoint_bub_ms(shaft, -2), ter_id("t_floor"));
    for (const auto z : {0, -1, -2}) { here.invalidate_map_cache(z); }
}

/// build_map_cache defers lightmaps only with CPU compute. CI runs the tests in both modes.
auto defers() -> bool { return cata_compute::uses_cpu_compute(); }

/// Turns off colored lighting for one test: build_map_cache defers no lightmap with it on.
struct without_colored_lighting {
    restore_on_out_of_scope<bool> restore{colored_lighting};
    without_colored_lighting() { colored_lighting = false; }
};

auto lm_at(const tripoint_bub_ms& pos) -> float {
    const auto& cache = get_map().access_cache(pos.z());
    return cache.lm[cache.idx(pos.x(), pos.y())];
}

} // namespace

/// Checks that build_map_cache defers the lightmap of a level that the player does not see and
/// that has no character, and that the first read builds it. Building it then saves time on each
/// map shift. The test builds the caches from the player's level, expects the lamp level deferred,
/// then reads the light at the lamp and expects it lit and no longer deferred.
TEST_CASE("unseen_level_lightmap_is_built_on_first_read", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());

    const auto& cache = here.access_cache(lamp_pos.z());
    REQUIRE(cache.lightmap_deferred == defers());

    CHECK(here.ambient_light_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    CHECK_FALSE(cache.lightmap_deferred);
}

/// Checks that each light reader builds a deferred lightmap on its first read. The test defers the
/// lamp level, reads the light at the lamp through one reader and expects the level built. The
/// visibility variables read the light at the player's tile, so that section moves the player next
/// to the lamp.
TEST_CASE("each_light_reader_builds_a_deferred_lightmap", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    const auto& cache = here.access_cache(lamp_pos.z());
    REQUIRE(cache.lightmap_deferred == defers());
    if (!defers()) { return; }

    SECTION("light_at") { CHECK(here.light_at(lamp_pos) >= lit_level::LIT); }
    SECTION("apparent_light_at") {
        here.apparent_light_at(lamp_pos, here.get_visibility_variables_cache());
    }
    SECTION("make_visibility_variables") {
        // avatar::setpos reads the light after the move, so set only the position.
        g->u.Character::setpos(lamp_pos + tripoint_rel_ms::east());
        REQUIRE(cache.lightmap_deferred);
        here.make_visibility_variables(lamp_pos.z());
    }
    CHECK_FALSE(cache.lightmap_deferred);
}

/// Checks that build_map_cache defers no lightmap while colored lighting is on. Colored light goes
/// down to the level below, and a lightmap built alone clears the tint that other levels cast on
/// it. The test turns on colored lighting, builds the caches from the player's level and expects
/// the lamp level built.
TEST_CASE("colored_lighting_builds_every_dirty_lightmap", "[lightmap][zlevel]") {
    const auto restore_colored_lighting = restore_on_out_of_scope(colored_lighting);
    colored_lighting = true;
    build_unseen_levels();
    get_map().build_map_cache(player_pos.z());

    CHECK_FALSE(get_map().access_cache(lamp_pos.z()).lightmap_deferred);
}

/// Checks that collecting the food tiles for monsters builds the deferred lightmaps of the levels
/// of those tiles. Monsters look for food on worker threads, where a read does not build a deferred
/// lightmap, and a flier above ground looks for food on the levels below it. The test builds the
/// ground lightmap at night, moves the player into a cellar and defers the ground lightmap at noon.
/// It puts a flier above food on the ground, collects the food tiles, plans on the thread pool and
/// expects the ground lightmap built and the food as the goal.
TEST_CASE("collecting_lure_tiles_builds_their_deferred_lightmaps", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    clear_all_state();
    auto& here = get_map();
    calendar::turn = calendar::turn_zero;
    g->reset_light_level();
    here.build_map_cache(player_pos.z());

    const auto cellar = player_pos + tripoint_below;
    here.ter_set(cellar, ter_id("t_floor"));
    g->place_player(cellar);
    const auto food = tripoint_bub_ms(44, 40, 0);
    here.add_item(food, item::spawn("test_pine_nuts"));
    auto& flier = spawn_test_monster("mon_test_flying_forager", tripoint_bub_ms(40, 40, 1));
    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();
    here.invalidate_map_cache(food.z());
    here.build_map_cache(cellar.z());
    REQUIRE(here.access_cache(food.z()).lightmap_deferred == defers());
    if (!defers()) { return; }

    while (!food_lure::is_search_turn(flier)) { calendar::turn += 1_turns; }
    const auto monsters = std::vector<monster*>{&flier};
    const auto tiles = food_lure::collect_lure_tiles(here, monsters);
    CHECK_FALSE(here.access_cache(food.z()).lightmap_deferred);

    const auto npcs = std::vector<npc*>{};
    const auto factions = monster::faction_snap_t{};
    const auto hostile = monster::hostile_fac_map_t{};
    const auto plans = compute_monster_plans({
        .monsters = monsters,
        .context = {&monsters, &npcs, &factions, &hostile, &tiles},
        .seed = 1,
        .parallel = true,
    });
    CHECK(plans.front().goal == food);
    clear_creatures();
}

/// Checks that a lightmap built alone on its first read equals the lightmap built together with the
/// player's level, and that the late build leaves the other lightmaps unchanged. Sunlight reaches
/// the lamp level only through a shaft whose middle level stays deferred, so the late build must
/// carry sunlight through a level that it does not build. The test reads the lamp level, copies its
/// lightmap, then builds the caches from the lamp level and compares the two lightmaps.
TEST_CASE("late_lightmap_matches_lightmap_built_with_player_level", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    REQUIRE(here.access_cache(-2).lightmap_deferred == defers());
    if (!defers()) { return; }
    REQUIRE(here.access_cache(-1).lightmap_deferred);
    const auto ground = here.access_cache(0).lm;

    here.ambient_light_at(lamp_pos);
    const auto late = here.access_cache(-2).lm;
    CHECK(here.access_cache(0).lm == ground);
    CHECK(here.access_cache(-1).lightmap_deferred);
    CHECK(lm_at(tripoint_bub_ms(shaft, -2)) > LIGHT_AMBIENT_LOW);

    here.invalidate_lightmap_caches();
    here.build_map_cache(lamp_pos.z());
    REQUIRE_FALSE(here.access_cache(-2).lightmap_deferred);
    CHECK(here.access_cache(-2).lm == late);
}

/// Checks that build_map_cache builds the lightmap of a level with a character at once, even if the
/// player does not see it. Characters read the light at their own tile when they act, and a late
/// build does not refresh the effects that the light gives them. The test puts an NPC next to the
/// lamp, builds the caches from the player's level and expects the lamp level built.
TEST_CASE("lightmap_of_level_with_character_is_built_at_once", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    spawn_npc(lamp_pos + tripoint_rel_ms::east(), "test_talker");
    auto& here = get_map();
    here.build_map_cache(player_pos.z());

    CHECK_FALSE(here.access_cache(lamp_pos.z()).lightmap_deferred);
    CHECK(lm_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    // Remove the NPC while its tile is open. The next clear_all_state buries this level in rock.
    clear_npcs();
}

/// Checks that build_map_cache builds the deferred lightmap of a level with a monster, also when
/// it skips the lightmap. Monsters plan their moves on worker threads and read the light at their
/// targets there, and a read on a worker thread does not build a deferred lightmap. Activity time
/// skips build the caches without the lightmap before the monsters plan. The test defers the lamp
/// level, puts a monster next to the lamp, builds the caches with and without the lightmap and
/// expects the lamp level built.
TEST_CASE("lightmap_of_level_with_monster_is_built_at_once", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    REQUIRE(here.access_cache(lamp_pos.z()).lightmap_deferred == defers());
    if (!defers()) { return; }
    spawn_test_monster("mon_test_special_attack", lamp_pos + tripoint_rel_ms::east());

    SECTION("with the lightmap") { here.build_map_cache(player_pos.z()); }
    SECTION("without the lightmap") { here.build_map_cache(player_pos.z(), true); }

    CHECK_FALSE(here.access_cache(lamp_pos.z()).lightmap_deferred);
    CHECK(lm_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    clear_creatures();
}

/// Checks that a glowing monster leaves no light on a deferred level after it leaves. A read builds
/// the lightmap of the level with the monster on it, and the next build_map_cache must see that
/// the light sources changed since that read. The test defers a dark cell two levels down, puts a
/// glowing monster in it, reads the light there, removes the monster, builds the caches again and
/// expects the cell no longer lit.
TEST_CASE("deferred_lightmap_drops_light_of_a_monster_that_left", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    const auto cell = tripoint_bub_ms(50, 50, lamp_pos.z());
    here.ter_set(cell, ter_id("t_floor"));
    here.invalidate_map_cache(cell.z());
    here.build_map_cache(player_pos.z());
    REQUIRE(here.access_cache(cell.z()).lightmap_deferred == defers());
    if (!defers()) { return; }

    spawn_test_monster("mon_test_glowing", cell);
    REQUIRE(here.ambient_light_at(cell) > LIGHT_AMBIENT_LIT);
    clear_creatures();
    here.build_map_cache(player_pos.z());

    CHECK(here.ambient_light_at(cell) < LIGHT_AMBIENT_LIT);
}

/// Checks that a colored lamp on the player's level keeps its tint on the level below after a read
/// of that level. Colored light goes down to the level below, and a lightmap built alone on its
/// first read clears the tint that other levels cast on it. The test turns on colored lighting,
/// puts a red lamp next to the player, builds the caches, reads the light below the player and
/// expects tinted tiles on the level below.
TEST_CASE("colored_tint_stays_on_the_level_below_after_a_read", "[lightmap][zlevel]") {
    // The test reads the colored light cache of the CPU lightmap.
    if (!cata_compute::uses_cpu_compute()) { return; }
    const auto restore_colored_lighting = restore_on_out_of_scope(colored_lighting);
    colored_lighting = true;
    build_unseen_levels();
    auto& here = get_map();
    here.add_item(player_pos + tripoint_rel_ms::south(), item::spawn("test_red_lamp"));
    here.build_map_cache(player_pos.z());

    here.ambient_light_at(player_pos + tripoint_below);
    const auto& below = here.access_cache(player_pos.z() - 1);
    CHECK(std::ranges::any_of(below.colored_light_cache, [](const auto v) { return v != 0u; }));
}

/// Checks that a read does not build a deferred lightmap alone while colored lighting is on. A
/// lightmap built alone clears the tint that other levels cast on its level. This happens when the
/// player turns on colored lighting before the next build_map_cache. The test defers the lamp
/// level, turns on colored lighting, reads the light at the lamp and expects the level still
/// deferred.
TEST_CASE("read_does_not_build_deferred_lightmap_with_colored_lighting", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    const auto& cache = here.access_cache(lamp_pos.z());
    REQUIRE(cache.lightmap_deferred == defers());
    if (!defers()) { return; }

    colored_lighting = true;
    here.invalidate_lightmap_caches();
    here.ambient_light_at(lamp_pos);

    CHECK(cache.lightmap_deferred);
}

/// Checks that a read does not build a deferred lightmap while the terrain caches of its level are
/// dirty, because the build reads them. This happens after a map shift and before build_map_cache.
/// The test defers the lamp level, marks its caches dirty, reads the light and expects the level
/// still deferred. After build_map_cache rebuilds the caches, the next read builds the lightmap.
TEST_CASE("deferred_lightmap_waits_for_current_map_caches", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    const auto& cache = here.access_cache(lamp_pos.z());
    REQUIRE(cache.lightmap_deferred == defers());
    if (!defers()) { return; }

    here.invalidate_map_cache(lamp_pos.z());
    here.ambient_light_at(lamp_pos);
    CHECK(cache.lightmap_deferred);

    here.build_map_cache(player_pos.z());
    REQUIRE(cache.lightmap_deferred);
    CHECK(here.ambient_light_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    CHECK_FALSE(cache.lightmap_deferred);
}

/// Checks that build_map_cache builds a deferred lightmap once the player starts to see its level.
/// The visibility pass reads the lightmap of every seen tile, so a level that stayed deferred would
/// show old light. The test builds the caches while walls hide the shaft, then opens the east wall,
/// moves the player into the gap and builds again, with or without the lightmap. Without it, the
/// visibility pass builds the level. The level below must then be built and lit by the sun through
/// the shaft.
TEST_CASE("deferred_lightmap_is_built_when_its_level_comes_into_view", "[lightmap][zlevel]") {
    const auto no_colored_lighting = without_colored_lighting{};
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());
    const auto& below = here.access_cache(-1);
    REQUIRE(below.lightmap_deferred == defers());
    if (!defers()) { return; }

    const auto gap = tripoint_bub_ms(shaft + point_east, 0);
    here.ter_set(gap, ter_id("t_grass"));
    const auto sub_before = here.get_abs_sub();
    g->place_player(gap);
    REQUIRE(here.get_abs_sub() == sub_before);
    SECTION("with the lightmap") { here.build_map_cache(gap.z()); }
    // Activity time skips build the caches without the lightmap, and the visibility pass builds it.
    SECTION("without the lightmap") {
        here.build_map_cache(gap.z(), true);
        here.update_visibility_cache(gap.z());
    }

    CHECK_FALSE(below.lightmap_deferred);
    CHECK(lm_at(tripoint_bub_ms(shaft, -1)) > LIGHT_AMBIENT_LOW);
}
