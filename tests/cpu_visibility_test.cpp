#include "../src/map/map.h"
#include "avatar.h"
#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "compute/compute_backend.h"
#include "coordinates.h"
#include "game.h"
#include "game_constants.h"
#include "item.h"
#include "map/lightmap.h"
#include "map/mapdata.h"
#include "map_helpers.h"
#include "math/line.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>

#if !defined(TILES) && !defined(_WIN32)
/// Step out from behind a wall and back without drawing a frame. Only the middle
/// view reveals the floor, so its symbol must survive the return to cover.
TEST_CASE("queued_walking_remembers_a_glimpse", "[walking][map_memory]") {
    clear_all_state();
    const auto old_pos = get_avatar().abs_pos();
    const auto cleanup = on_out_of_scope([&] {
        get_avatar().setpos(old_pos);
        clear_all_state();
    });
    set_time(calendar::turn_zero + 12_hours);
    auto& you = get_avatar();
    auto& here = get_map();
    const auto start = tripoint_bub_ms(g_half_mapsize_x + 4, g_half_mapsize_y + 4, 0);
    const auto side = start + tripoint_rel_ms::east();
    const auto target = side + tripoint_rel_ms(0, -5, 0);
    here.ter_set(start + tripoint_rel_ms::north(), ter_id("t_wall"));
    here.ter_set(target, ter_id("t_floor"));
    you.setpos(start);
    const auto pos = bub_to_abs(target);
    you.clear_memorized_tile(pos);
    here.set_memory_seen_cache_dirty(target);
    const auto visit = [&](const auto& p) {
        you.setpos(p);
        here.build_map_cache(0);
        here.update_visibility_cache(0);
        return here.pl_sees(target, -1);
    };
    REQUIRE_FALSE(visit(start));
    REQUIRE(you.get_memorized_symbol(pos) == 0);
    REQUIRE(visit(side));
    REQUIRE_FALSE(visit(start));
    const auto original = here.ter(target)->symbol();
    CHECK(you.get_memorized_symbol(pos) == original);

    // A change in cover stays hidden until the cached side view sees it again.
    REQUIRE(here.ter_set(target, ter_id("t_pavement_y")));
    REQUIRE(here.ter(target)->symbol() != original);
    REQUIRE_FALSE(visit(start));
    CHECK(you.get_memorized_symbol(pos) == original);
    REQUIRE(visit(side));
    CHECK(you.get_memorized_symbol(pos) == here.ter(target)->symbol());
}
#endif

/// Check the CPU sight cache two levels up. Either a floor or opaque furniture in the
/// intervening open air must hide the tile that is visible through the empty sky.
TEST_CASE("intervening_obstacles_block_the_view_upward", "[vision][zlevel]") {
    if (!cata_compute::uses_cpu_compute()) { return; }
    clear_all_state();
    auto& here = get_map();
    const auto origin = tripoint_bub_ms(60, 60, 1);
    const auto above = origin + tripoint_above;
    g->place_player(origin);
    const auto seen = [&] {
        for (auto z = origin.z(); z <= OVERMAP_HEIGHT; ++z) { here.invalidate_map_cache(z); }
        here.build_map_cache(origin.z());
        const auto& cache = here.access_cache(above.z() + 1);
        return cache.seen_cache[cache.idx(origin.x(), origin.y())];
    };
    REQUIRE(seen() > 0.0f);
    SECTION("roof") { here.ter_set(above, ter_id("t_floor")); }
    SECTION("opaque furniture without a floor") {
        for (const auto& p : here.points_in_radius(above, 2)) {
            here.furn_set(p, furn_id("f_bookcase"));
        }
    }
    CHECK(seen() == 0.0f);
}

/// A dirty level that no ray or camera reaches takes a distance-only path. Every cell must equal
/// the full per-tile calculation.
TEST_CASE("unseen_level_visibility_matches_apparent_light", "[vision][zlevel]") {
    if (!cata_compute::uses_cpu_compute()) { return; }
    clear_all_state();
    auto& here = get_map();
    const auto restore_distance = restore_on_out_of_scope(trigdist);
    trigdist = GENERATE(true, false);
    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto z = -OVERMAP_DEPTH;
    g->place_player(origin);
    here.build_map_cache(origin.z());
    const auto& cache = here.access_cache(z);
    const auto visible = [](const float v) { return v > LIGHT_TRANSPARENCY_SOLID; };
    REQUIRE_FALSE(cache.seen_cache_lit);
    REQUIRE_FALSE(cache.camera_cache_lit);
    REQUIRE(std::ranges::none_of(cache.seen_cache, visible));
    REQUIRE(std::ranges::none_of(cache.camera_cache, visible));
    here.mark_visibility_cache_dirty(z);
    here.update_visibility_cache(origin.z());
    const auto actual = cache.visibility_cache;
    here.mark_visibility_cache_dirty(z);
    const auto& vars = here.get_visibility_variables_cache();
    for (auto x = 0; x < cache.cache_x; ++x) {
        for (auto y = 0; y < cache.cache_y; ++y) {
            const auto p = tripoint_bub_ms(x, y, z);
            const auto expected = here.apparent_light_at(p, vars, rl_dist(origin, p));
            if (actual[cache.idx(x, y)] != expected) {
                CAPTURE(p, trigdist);
                FAIL("Wrong visibility on a level with no line of sight");
            }
        }
    }
}

/// A digging monster replaces grass with dirt. Keep the lightmap for that change, but
/// invalidate it for a new wall, a hole to the next floor or a luminous tile.
TEST_CASE("terrain_changes_invalidate_only_affected_lighting", "[lightmap][walking]") {
    clear_all_state();
    auto& here = get_map();
    const auto p = get_avatar().bub_pos() + tripoint_rel_ms::east();
    here.ter_set(p, ter_id("t_grass"));
    here.build_map_cache(p.z());
    const auto& cache = here.access_cache(p.z());
    const auto generation = cache.lm_cpu_cache_generation;
    REQUIRE(here.ter_set(p, ter_id("t_dirtmound")));
    CHECK(cache.lm_cpu_cache_generation == generation);
    SECTION("wall") { REQUIRE(here.ter_set(p, ter_id("t_wall"))); }
    SECTION("hole") { REQUIRE(here.ter_set(p, ter_id("t_open_air"))); }
    SECTION("light source") { REQUIRE(here.ter_set(p, ter_id("t_lava"))); }
    CHECK(cache.lm_cpu_cache_generation != generation);
}

/// Walk back to the same tile. Compare its sight and brightness grids with a forced rebuild,
/// both on an unchanged map and after a light source or an opaque wall appeared.
TEST_CASE("backtracking_sees_current_light_and_obstacles", "[vision][walking]") {
    if (!cata_compute::uses_cpu_compute()) { return; }
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto start = tripoint_bub_ms(g_half_mapsize_x + 4, g_half_mapsize_y + 4, 0);
    const auto side = start + tripoint_rel_ms::east();
    const auto refresh = [&](const auto& p) {
        you.setpos(p);
        here.invalidate_visibility_caches();
        here.build_map_cache(0);
        here.update_visibility_cache(0);
    };
    refresh(start);
    refresh(side);
    SECTION("unchanged") {}
    SECTION("return around a square") {
        refresh(side + tripoint_rel_ms::south());
        refresh(start + tripoint_rel_ms::south());
    }
    SECTION("new wall") { here.ter_set(side, ter_id("t_wall")); }
    SECTION("new light") { here.add_item(side, item::spawn("test_lamp")); }
    refresh(start);
    const auto& cache = here.access_cache(0);
    const auto seen = cache.seen_cache;
    const auto light = cache.visibility_cache;
    here.invalidate_map_cache(0);
    refresh(start);
    CHECK((seen == cache.seen_cache));
    CHECK((light == cache.visibility_cache));
}
