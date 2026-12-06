#include "../src/map/map.h"
#include "../src/map/mapdata.h"
#include "avatar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "game.h"
#include "map_helpers.h"
#include "monster.h"
#include "options_helpers.h"
#include "sounds.h"
#include "state_helpers.h"
#include "tile_helpers.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace {
struct sound_direction_case {
    tripoint_abs_ms listener;
    uint8_t expected;
    const char* label;
};
} // namespace

TEST_CASE("sound_direction_index_matches_compass_directions", "[sound]") {
    const auto source = test_origin;
    const auto cases = std::array<sound_direction_case, 12>{{
        {source + tripoint_rel_ms(-10, -10, 0), SDI_NW, "northwest"},
        {source + tripoint_rel_ms(0, -10, 0), SDI_N, "north"},
        {source + tripoint_rel_ms(10, -10, 0), SDI_NE, "northeast"},
        {source + tripoint_rel_ms(10, 0, 0), SDI_E, "east"},
        {source + tripoint_rel_ms(10, 10, 0), SDI_SE, "southeast"},
        {source + tripoint_rel_ms(0, 10, 0), SDI_S, "south"},
        {source + tripoint_rel_ms(-10, 10, 0), SDI_SW, "southwest"},
        {source + tripoint_rel_ms(-10, 0, 0), SDI_W, "west"},
        {source + tripoint_rel_ms(10, -1, 0), SDI_E, "slightly north of east"},
        {source + tripoint_rel_ms(10, 1, 0), SDI_E, "slightly south of east"},
        {source + tripoint_rel_ms(-10, -1, 0), SDI_W, "slightly north of west"},
        {source + tripoint_rel_ms(-10, 1, 0), SDI_W, "slightly south of west"},
    }};

    for (const auto& test_case : cases) {
        CAPTURE(test_case.label);
        CHECK(
            sounds::
                direction_index_to_sound_source(abs_to_bub(source), abs_to_bub(test_case.listener))
            == test_case.expected);
    }

    CHECK(sounds::direction_index_to_sound_source(
              abs_to_bub(source), abs_to_bub(source + tripoint_rel_ms::below()))
          == SDI_DOWN);
    CHECK(sounds::direction_index_to_sound_source(
              abs_to_bub(source), abs_to_bub(source + tripoint_rel_ms::above()))
          == SDI_UP);
}

TEST_CASE("sound_filter_key_distinguishes_noise_fear", "[sound]") {
    auto ignores_noise = sound_filter_key();
    auto fears_noise = ignores_noise;
    fears_noise.noise_fear = true;

    CHECK_FALSE(ignores_noise == fears_noise);

    auto filter_keys = std::unordered_set<sound_filter_key>();
    filter_keys.insert(ignores_noise);
    filter_keys.insert(fears_noise);

    CHECK(filter_keys.size() == 2);
}

TEST_CASE("queued_sounds_outside_resized_map_are_discarded", "[sound][resize]") {
    auto& here = get_map();
    const auto old_size = here.getmapsize();
    const auto cleanup = on_out_of_scope([&]() {
        sounds::reset_sounds();
        sounds::clear_floodfill_que(true);
        here.resize(old_size);
    });
    sounds::reset_sounds();
    here.resize(13);
    const auto map_origin_abs = tripoint_abs_ms(project_to<coords::ms>(here.get_abs_sub()), 0);
    const auto sources_abs = std::array{
        map_origin_abs + tripoint_rel_ms(108, 0, 5), map_origin_abs + tripoint_rel_ms(0, 108, 5),
        map_origin_abs + tripoint_rel_ms(146, 40, 5), map_origin_abs + tripoint_rel_ms(107, 107, 5),
        map_origin_abs + tripoint_rel_ms(0, 0, 5)};
    for (const auto& source_abs : sources_abs) {
        const auto source = abs_to_map_local(here, source_abs);
        REQUIRE(here.inbounds(source));
        sounds::sound(
            {.volume = 50,
             .origin = source,
             .category = sounds::sound_t::movement,
             .description = "gasping",
             .movement_noise = true,
             .from_monster = true});
    }
    here.resize(9);
    here.batch_flood_fill_sounds();

    const auto& instances = here.m_sound_cache.sound_instances;
    REQUIRE(instances.size() == 2);
    CHECK(map_local_to_abs(here, instances[0].origin) == sources_abs[3]);
    CHECK(map_local_to_abs(here, instances[1].origin) == sources_abs[4]);
    here.batch_flood_fill_sounds();
    CHECK(instances.size() == 2);
}

TEST_CASE("sounds_keep_absolute_positions_when_reality_bubble_resizes", "[sound][resize]") {
#if defined(TILES)
    const auto tiles = tile_context_fixture(true);
    REQUIRE(tiles.valid());
#endif
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto original_position = you.abs_pos();
    const auto original_map_origin = here.get_abs_sub();
    const auto original_bubble_size = g_reality_bubble_size;
    const auto cleanup = on_out_of_scope([&]() {
        sounds::reset_sounds();
        sounds::clear_floodfill_que(true);
        // Re-applying a bubble size re-centers the map on the player, so restore
        // the player position first.  Drive the resize machinery through the
        // original option value, then restore the initial map window so tests
        // sharing this process see the same map origin and scale as at process
        // start.
        you.setpos(original_position);
        {
            const auto initial_bubble =
                override_option("REALITY_BUBBLE_SIZE", std::to_string(original_bubble_size));
            g->on_options_changed();
        }
        here.resize(g_mapsize);
        here.load(original_map_origin, false);
        clear_all_state();
    });
    const auto larger_bubble = override_option("REALITY_BUBBLE_SIZE", "5");
    g->on_options_changed();
    const auto map_origin_abs = tripoint_abs_ms(project_to<coords::ms>(here.get_abs_sub()), 0);
    you.setpos(map_origin_abs + tripoint_rel_ms(72, 72, 0));
    here.build_map_cache(0);
    sounds::reset_sounds();

    const auto cached_absolute = map_origin_abs + tripoint_rel_ms(80, 80, 0);
    const auto cached_source = abs_to_bub(cached_absolute);
    sounds::sound(
        {.volume = 50,
         .origin = cached_source,
         .category = sounds::sound_t::movement,
         .description = "footsteps",
         .from_player = true});
    auto& instances = here.m_sound_cache.sound_instances;
    REQUIRE(instances.size() == 1);
    const auto cached_volume = instances.front().vol_at_tri(cached_source);
    REQUIRE(cached_volume > 0);
    here.m_sound_cache.sound_list_filtered[sound_filter_key()] = {0};

    const auto retained_sources = std::array{
        map_origin_abs + tripoint_rel_ms(24, 24, 0), map_origin_abs + tripoint_rel_ms(131, 24, 0),
        map_origin_abs + tripoint_rel_ms(24, 131, 0),
        map_origin_abs + tripoint_rel_ms(131, 131, 0)};
    const auto discarded_sources = std::array{
        map_origin_abs + tripoint_rel_ms(23, 80, 0), map_origin_abs + tripoint_rel_ms(132, 80, 0),
        map_origin_abs + tripoint_rel_ms(80, 23, 0), map_origin_abs + tripoint_rel_ms(80, 132, 0)};
    auto retained_absolute = std::vector<tripoint_abs_ms>{cached_absolute};
    for (const auto& source_abs : retained_sources) { retained_absolute.push_back(source_abs); }
    for (const auto& sources : {retained_sources, discarded_sources}) {
        for (const auto& source_abs : sources) {
            const auto source = abs_to_bub(source_abs);
            sounds::sound(
                {.volume = 50,
                 .origin = source,
                 .category = sounds::sound_t::movement,
                 .description = "gasping",
                 .from_monster = true});
        }
    }

    {
        const auto smaller_bubble = override_option("REALITY_BUBBLE_SIZE", "3");
        g->on_options_changed();
        REQUIRE(here.getmapsize() == 9);
        REQUIRE(instances.size() == 1);
        REQUIRE(map_local_to_abs(here, instances.front().origin) == cached_absolute);
        CHECK(here.m_sound_cache.sound_list_filtered.empty());
        CHECK(instances.front().vol_at_tri(instances.front().origin) == cached_volume);

        here.batch_flood_fill_sounds();
        REQUIRE(instances.size() == retained_absolute.size());
        for (const auto& sound : instances) {
            CHECK(here.inbounds(sound.origin));
            CHECK(sound.origin == sound.sound.origin);
            CHECK(std::ranges::contains(retained_absolute, map_local_to_abs(here, sound.origin)));
        }

        sounds::sound(
            {.volume = 50,
             .origin = instances.front().origin,
             .category = sounds::sound_t::movement,
             .description = "gasping",
             .from_monster = true});
    }

    g->on_options_changed();
    REQUIRE(here.getmapsize() == 13);
    here.batch_flood_fill_sounds();
    REQUIRE(instances.size() == retained_absolute.size() + 1);
    for (const auto& sound : instances) {
        CHECK(here.inbounds(sound.origin));
        CHECK(sound.origin == sound.sound.origin);
        CHECK(std::ranges::contains(retained_absolute, map_local_to_abs(here, sound.origin)));
    }
    CHECK(instances.front().origin == cached_source);
    CHECK(instances.front().vol_at_tri(cached_source) == cached_volume);
    CHECK(instances.back().origin == cached_source);
}

namespace {
const auto effect_sleep = efftype_id("sleep");

auto sleeper_wakes_from(const short volume) -> bool {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() {
        sounds::reset_sounds();
        sounds::clear_floodfill_que(true);
    });
    auto& here = get_map();
    auto& you = get_avatar();
    const auto origin = bub_test_origin();
    you.setpos(origin);
    here.build_map_cache(origin.z());
    sounds::reset_sounds();
    you.add_effect(effect_sleep, 1_hours);
    sounds::sound(
        {.volume = volume,
         .origin = origin + tripoint_rel_ms::east(),
         .category = sounds::sound_t::music,
         .description = "music"});
    here.batch_flood_fill_sounds();
    sounds::process_sound_markers(&you);
    return !you.has_effect(effect_sleep);
}
} // namespace

// Ambient volume above ground is 35 dB, so a sleeper wakes from sounds past 45 dB.
// Checks a 70 dB car stereo on the next tile wakes the sleeper.
// A 30 dB sound is audible but below ambient, so it does not wake the sleeper.
TEST_CASE("sleeper_wakes_from_sounds_louder_than_ambient", "[sound][sleep]") {
    CHECK(sleeper_wakes_from(70));
    CHECK_FALSE(sleeper_wakes_from(30));
}

// Builds two walls 13 tiles long: one on row y=62 from x=54 to x=66, and one on column x=50 from
// y=54 to y=66. A roof covers each wall and the row or column next to it. Submaps are 12 tiles
// wide, so each wall crosses a submap edge between 59 and 60. Checks that each wall tile from 56 to
// 64 absorbs 4000, the full wall value. Tiles 59 and 60 get this value only if the wall tile on the
// other submap counts as a neighbor.
TEST_CASE("wall_absorbs_sound_the_same_on_both_sides_of_a_submap_edge", "[sound]") {
    clear_all_state();
    auto& here = get_map();
    const auto build_roofed_wall = [&](const tripoint_bub_ms& p, const point& side) {
        here.ter_set(p, t_wall);
        here.ter_set(p + tripoint_above, t_floor);
        here.ter_set(p + side + tripoint_above, t_floor);
    };
    for (auto i = 54; i <= 66; ++i) {
        build_roofed_wall(tripoint_bub_ms(i, 62, 0), point_south);
        build_roofed_wall(tripoint_bub_ms(50, i, 0), point_east);
    }
    here.build_map_cache(0);
    const auto& cache = here.get_cache_ref(0);
    for (auto i = 56; i <= 64; ++i) {
        CAPTURE(i);
        CHECK(cache.absorption_cache[cache.idx(i, 62)] == SOUND_ABSORPTION_WALL);
        CHECK(cache.absorption_cache[cache.idx(50, i)] == SOUND_ABSORPTION_WALL);
    }
}

// Builds two walls 3 tiles long without a roof, each on the last row of a submap: from (46,47) to
// (48,47) and from (71,71) to (73,71). Each has one more wall on the next row, diagonal to the
// middle wall and across a submap corner: (48,48) and (71,72). A roof covers the two other tiles on
// that row next to the middle wall. Checks that the middle wall absorbs 4000, the full wall value.
// It gets this value only if the diagonal wall in the other submap counts as a neighbor.
TEST_CASE("wall_absorbs_sound_with_a_diagonal_neighbor_across_a_submap_corner", "[sound]") {
    clear_all_state();
    auto& here = get_map();
    const auto build_wall = [&](const tripoint_bub_ms& middle, const int dx) {
        for (auto x = -1; x <= 1; ++x) { here.ter_set(middle + point(x, 0), t_wall); }
        here.ter_set(middle + point(dx, 1), t_wall);
        here.ter_set(middle + tripoint(-dx, 1, 1), t_floor);
        here.ter_set(middle + tripoint(0, 1, 1), t_floor);
    };
    build_wall(tripoint_bub_ms(47, 47, 0), 1);
    build_wall(tripoint_bub_ms(72, 71, 0), -1);
    here.build_map_cache(0);
    const auto& cache = here.get_cache_ref(0);
    CHECK(cache.absorption_cache[cache.idx(47, 47)] == SOUND_ABSORPTION_WALL);
    CHECK(cache.absorption_cache[cache.idx(72, 71)] == SOUND_ABSORPTION_WALL);
}

namespace {
auto hear_from(monster& listener, const tripoint_bub_ms& origin, const short heard_vol) -> void {
    listener.hear_sound(
        {.volume = 120,
         .origin = origin,
         .category = sounds::sound_t::alarm,
         .description = "alarm"},
        heard_vol, AMBIENT_VOLUME_ABOVEGROUND, false, false);
}
} // namespace

/// Checks follow turns of a zombie 40 tiles from a 110 dB car horn: wandf must exceed the distance
/// to wander_pos (#11163). Sends the horn through the same flood fill and process_sounds() pass as
/// a game turn.
TEST_CASE("gives_a_zombie_enough_follow_turns_to_reach_a_distant_horn", "[sound][monster]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() {
        sounds::reset_sounds();
        sounds::clear_floodfill_que(true);
    });
    auto& here = get_map();
    get_avatar().setpos(tripoint_bub_ms(60, 100, 0));
    auto& zombie = spawn_test_monster("mon_zombie", tripoint_bub_ms(100, 60, 0));
    const auto horn = tripoint_bub_ms(60, 60, 0);
    here.build_map_cache(0);
    sounds::reset_sounds();
    sounds::sound(
        {.volume = 110, .origin = horn, .category = sounds::sound_t::alarm, .description = "HONK"});
    here.batch_flood_fill_sounds();
    sounds::process_sounds();

    CHECK(square_dist(zombie.wander_pos, horn) <= 12);
    CHECK(zombie.wandf > rl_dist(zombie.bub_pos(), zombie.wander_pos));
}

/// Checks wander_pos of a zombie after a 90 dB sound 5 tiles away, then a second sound 40 tiles
/// away. Expects wander_pos at the near sound after a 60 dB second sound, and at the far sound
/// after a 120 dB second sound. Guards the turn comparison in hear_sound() against the distance
/// term in follow turns. Calls hear_sound() directly with fixed heard volumes.
TEST_CASE("keeps_the_louder_sound_regardless_of_distance", "[sound][monster]") {
    clear_all_state();
    auto& zombie = spawn_test_monster("mon_zombie", tripoint_bub_ms(60, 70, 0));
    const auto near = tripoint_bub_ms(65, 70, 0);
    const auto far = tripoint_bub_ms(100, 70, 0);
    hear_from(zombie, near, 9000);

    SECTION("keep the near sound after a quieter far sound") {
        hear_from(zombie, far, 6000);
        CHECK(square_dist(zombie.wander_pos, near) <= 4);
    }
    SECTION("switch to a louder far sound") {
        hear_from(zombie, far, 12000);
        CHECK(square_dist(zombie.wander_pos, far) <= 2);
    }
}
