#include "../src/map/map.h"
#include "cached_options.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "compute/compute_backend.h"
#include "coordinates.h"
#include "game.h"
#include "game_constants.h"
#include "map/lightmap.h"
#include "math/line.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>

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
