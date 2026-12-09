#include "../src/map/map.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "compute/compute_backend.h"
#include "coordinates.h"
#include "game.h"
#include "item.h"
#include "map/lightmap.h"
#include "map_helpers.h"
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
    build_unseen_levels();
    auto& here = get_map();
    here.build_map_cache(player_pos.z());

    const auto& cache = here.access_cache(lamp_pos.z());
    REQUIRE(cache.lightmap_deferred == defers());

    CHECK(here.ambient_light_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    CHECK_FALSE(cache.lightmap_deferred);
}

/// Checks that a lightmap built alone on its first read equals the lightmap built together with the
/// player's level, and that the late build leaves the other lightmaps unchanged. Sunlight reaches
/// the lamp level only through a shaft whose middle level stays deferred, so the late build must
/// carry sunlight through a level that it does not build. The test reads the lamp level, copies its
/// lightmap, then builds the caches from the lamp level and compares the two lightmaps.
TEST_CASE("late_lightmap_matches_lightmap_built_with_player_level", "[lightmap][zlevel]") {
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
/// build at that time would change their effects while they iterate them. The test puts an NPC next
/// to the lamp, builds the caches from the player's level and expects the lamp level built.
TEST_CASE("lightmap_of_level_with_character_is_built_at_once", "[lightmap][zlevel]") {
    build_unseen_levels();
    spawn_npc(lamp_pos + tripoint_rel_ms::east(), "test_talker");
    auto& here = get_map();
    here.build_map_cache(player_pos.z());

    CHECK_FALSE(here.access_cache(lamp_pos.z()).lightmap_deferred);
    CHECK(lm_at(lamp_pos) > LIGHT_AMBIENT_LIT);
    // Remove the NPC while its tile is open. The next clear_all_state buries this level in rock.
    clear_npcs();
}

/// Checks that a read does not build a deferred lightmap while the terrain caches of its level are
/// dirty, because the build reads them. This happens after a map shift and before build_map_cache.
/// The test defers the lamp level, marks its caches dirty, reads the light and expects the level
/// still deferred. After build_map_cache rebuilds the caches, the next read builds the lightmap.
TEST_CASE("deferred_lightmap_waits_for_current_map_caches", "[lightmap][zlevel]") {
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
/// moves the player into the gap and builds again. The level below must then be built and lit by
/// the sun through the shaft.
TEST_CASE("deferred_lightmap_is_built_when_its_level_comes_into_view", "[lightmap][zlevel]") {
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
    here.build_map_cache(gap.z());

    CHECK_FALSE(below.lightmap_deferred);
    CHECK(lm_at(tripoint_bub_ms(shaft, -1)) > LIGHT_AMBIENT_LOW);
}
