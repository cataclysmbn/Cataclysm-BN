#include "../src/map/map.h"
#include "../src/overmap/overmapbuffer.h"
#include "avatar.h"
#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "map/lightmap.h"
#include "map_helpers.h"
#include "options_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

TEST_CASE("solar_cache_uses_date_sensitive_hour", "[vision][zlevel][sun]") {
    clear_all_state();

    const auto fov3d_occlusion = override_option("FOV_3D_OCCLUSION", "true");
    const auto restore_angled_sunlight_shadows = restore_on_out_of_scope<bool>(
        angled_sunlight_shadows);
    angled_sunlight_shadows = true;

    auto& here = get_map();
    const auto one_season = calendar::season_length();
    const auto summer_after_sunrise = calendar::turn_zero + one_season + 5_hours + 30_minutes;
    const auto winter_before_sunrise = calendar::turn_zero + one_season * 3 + 5_hours + 30_minutes;
    const auto sample = tripoint_bub_ms(60, 60, OVERMAP_HEIGHT);

    REQUIRE(time_past_midnight(summer_after_sunrise) == time_past_midnight(winter_before_sunrise));
    REQUIRE(summer_after_sunrise > sunrise(summer_after_sunrise));
    REQUIRE(summer_after_sunrise < sunset(summer_after_sunrise));
    REQUIRE(winter_before_sunrise < sunrise(winter_before_sunrise));

    calendar::turn = summer_after_sunrise;
    g->reset_light_level();
    here.invalidate_map_cache(sample.z());
    here.build_map_cache(sample.z());

    const auto& summer_cache = here.access_cache(sample.z());
    const auto sample_idx = static_cast<size_t>(summer_cache.idx(sample.x(), sample.y()));
    const auto summer_light = summer_cache.lm[sample_idx];
    REQUIRE(summer_light > LIGHT_AMBIENT_LIT);

    calendar::turn = winter_before_sunrise;
    g->reset_light_level();
    here.build_map_cache(sample.z());

    const auto& winter_cache = here.access_cache(sample.z());
    CHECK(winter_cache.lm[sample_idx] < summer_light);
    CHECK(winter_cache.lm[sample_idx] < LIGHT_AMBIENT_LIT);
}

TEST_CASE("opening_floor_invalidates_below_seen_cache", "[vision][zlevel]") {
    clear_all_state();

    map& here = get_map();

    const ter_id t_floor("t_floor");
    const ter_id t_open_air("t_open_air");

    // Place the player on z=1 so we have a meaningful "below".
    g->place_player(tripoint_bub_ms(60, 60, 1));

    const auto hole_pos = g->u.bub_pos() + point_east;

    // Ensure deterministic starting terrain.
    here.ter_set(hole_pos, t_floor);
    here.ter_set(hole_pos + tripoint_below, t_floor);

    // Simulate the pre-breach state where the below-z tile wasn't previously seen.
    level_cache& below_cache = here.access_cache(hole_pos.z() - 1);
    below_cache.seen_cache_dirty = false;
    below_cache.seen_cache[below_cache.idx(hole_pos.x(), hole_pos.y())] = 0.0f;
    below_cache.camera_cache[below_cache.idx(hole_pos.x(), hole_pos.y())] = 0.0f;

    REQUIRE_FALSE(here.access_cache(hole_pos.z() - 1).seen_cache_dirty);

    // Breach the floor (what explosions often do). This must invalidate the below-z seen cache.
    here.ter_set(hole_pos, t_open_air);

    CHECK(here.access_cache(hole_pos.z() - 1).seen_cache_dirty);
}

TEST_CASE("solid_floor_blocks_directly_below_visibility", "[vision][zlevel]") {
    clear_all_state();

    map& here = get_map();

    const ter_id t_floor("t_floor");

    g->place_player(tripoint_bub_ms(60, 60, 1));

    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();

    const auto player_pos = g->u.bub_pos();
    const auto below_pos = player_pos + tripoint_below;

    here.ter_set(player_pos, t_floor);
    here.ter_set(below_pos, t_floor);

    here.invalidate_map_cache(player_pos.z());
    here.invalidate_map_cache(below_pos.z());
    here.build_map_cache(player_pos.z());
    here.update_visibility_cache(player_pos.z());

    const level_cache& below_cache = here.access_cache(below_pos.z());
    CHECK(below_cache.seen_cache[below_cache.idx(below_pos.x(), below_pos.y())] == 0.0f);
    CHECK(below_cache.visibility_cache[below_cache.idx(below_pos.x(), below_pos.y())]
          == lit_level::BLANK);
}

TEST_CASE("opening_floor_rebuilds_below_visibility", "[vision][zlevel]") {
    clear_all_state();

    map& here = get_map();

    const ter_id t_floor("t_floor");
    const ter_id t_open_air("t_open_air");

    g->place_player(tripoint_bub_ms(60, 60, 1));

    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();

    const auto hole_pos = g->u.bub_pos() + point_east;

    here.ter_set(hole_pos, t_open_air);
    here.ter_set(hole_pos + tripoint_below, t_floor);

    here.invalidate_map_cache(hole_pos.z());
    here.invalidate_map_cache(hole_pos.z() - 1);
    here.build_map_cache(g->u.bub_pos().z());
    here.update_visibility_cache(g->u.bub_pos().z());

    const level_cache& below_cache = here.access_cache(hole_pos.z() - 1);

    CHECK(below_cache.visibility_cache[below_cache.idx(hole_pos.x(), hole_pos.y())]
          != lit_level::BLANK);
}

/// Checks that a player with clairvoyance sees the tile below through a floor. Clairvoyance does
/// not mark the level below dirty, so update_visibility_cache must not skip that clean level. The
/// test puts a floor between the player and the tile below, builds the caches, gives the player
/// clairvoyance and expects BRIGHT below.
TEST_CASE("clairvoyance_reaches_a_clean_level_below", "[vision][zlevel]") {
    clear_all_state();

    auto& here = get_map();
    g->place_player(tripoint_bub_ms(60, 60, 1));
    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();

    const auto player_pos = g->u.bub_pos();
    const auto below_pos = player_pos + tripoint_below;
    here.ter_set(player_pos, ter_id("t_floor"));
    here.ter_set(below_pos, ter_id("t_floor"));
    here.invalidate_map_cache(player_pos.z());
    here.invalidate_map_cache(below_pos.z());
    here.build_map_cache(player_pos.z());
    here.update_visibility_cache(player_pos.z());

    const auto& below_cache = here.access_cache(below_pos.z());
    const auto below_idx = below_cache.idx(below_pos.x(), below_pos.y());
    REQUIRE(below_cache.visibility_cache[below_idx] == lit_level::BLANK);

    g->u.add_effect(efftype_id("test_clairvoyance"), 1_hours);
    g->u.recalc_sight_limits();
    REQUIRE(g->u.clairvoyance() >= 1);
    here.build_map_cache(player_pos.z());
    REQUIRE_FALSE(below_cache.visibility_cache_dirty);

    here.update_visibility_cache(player_pos.z());

    CHECK(below_cache.visibility_cache[below_idx] == lit_level::BRIGHT);
    g->u.remove_effect(efftype_id("test_clairvoyance"));
}

TEST_CASE("map_cache_build_clears_seen_cache_dirty", "[vision][zlevel]") {
    // If the flag stays set, every later build_map_cache call rebuilds the seen cache again.
    clear_all_state();

    auto& here = get_map();
    const auto z = g->u.bub_pos().z();
    here.set_seen_cache_dirty(z);
    REQUIRE(here.access_cache(z).seen_cache_dirty);

    here.build_map_cache(z);

    CHECK_FALSE(here.access_cache(z).seen_cache_dirty);
}

/// Moves the player 4 submaps east without shifting the map, so the player's reality bubble origin
/// and the map origin differ. After a visibility update at noon, the overmap tile at map submap 1
/// is seen and the tile at map submap 12 stays unseen.
TEST_CASE("visibility_marks_seen_overmap_tiles_where_the_map_is", "[vision]") {
    clear_all_state();
    auto& here = get_map();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    g->u.Character::setpos(tripoint_bub_ms(108, 60, 0));
    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();

    auto& overmaps = get_overmapbuffer(here.get_bound_dimension());
    const auto omt_at = [&](const int sm_x) {
        return project_to<coords::omt>(map_local_to_abs(here, tripoint_bub_sm(sm_x, 5, 0)));
    };
    const auto seen_tile = omt_at(1);
    const auto unseen_tile = omt_at(12);
    overmaps.set_seen(seen_tile, false);
    overmaps.set_seen(unseen_tile, false);

    here.build_map_cache(0);
    here.update_visibility_cache(0);

    CHECK(overmaps.seen(seen_tile));
    CHECK_FALSE(overmaps.seen(unseen_tile));
}
