#include "../src/map/map.h"
#include "../src/map/mapdata.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "map_helpers.h"
#include "monster.h"
#include "monster_plan.h"
#include "state_helpers.h"

#include <memory>

struct tripoint;

static auto spawn_and_clear(const tripoint_abs_ms& pos_abs, bool set_floor) -> monster& {
    if (set_floor) { get_map().set(abs_to_bub(pos_abs), t_floor, f_null); }
    return spawn_test_monster("mon_zombie", abs_to_bub(pos_abs));
}

static const time_point midday = calendar::turn_zero + 12_hours;

TEST_CASE("monsters shouldn't see through floors", "[vision]") {
    clear_all_state();
    calendar::turn = midday;
    const auto origin_abs = test_origin;
    monster& upper = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 5, 0), true);
    monster& adjacent = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 6, 0), true);
    monster& distant = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 3, 0), true);
    monster& lower = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 5, -1), true);
    monster& deep = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 5, -2), true);
    monster& sky = spawn_and_clear(origin_abs + tripoint_rel_ms(5, 5, 1), false);

    // First check monsters whose vision should be blocked by floors.
    // One intervening floor between monsters.
    CHECK(!upper.sees(lower));
    CHECK(!lower.sees(upper));
    // Two intervening floors between monsters.
    CHECK(!upper.sees(deep));
    CHECK(!deep.sees(upper));
    // One intervening floor and an open space between monsters.
    CHECK(!sky.sees(lower));
    CHECK(!lower.sees(sky));
    // One intervening floor between monsters, and offset one tile horizontally.
    CHECK(!adjacent.sees(lower));
    CHECK(!lower.sees(adjacent));
    // One intervening floor between monsters, and offset two tiles horizontally.
    CHECK(!distant.sees(lower));
    CHECK(!lower.sees(distant));
    // Two intervening floors between monsters, and offset one tile horizontally.
    CHECK(!adjacent.sees(deep));
    CHECK(!deep.sees(adjacent));
    // Two intervening floor between monsters, and offset two tiles horizontally.
    CHECK(!distant.sees(deep));
    CHECK(!deep.sees(distant));

    // Then cases where they should be able to see each other.
    // No floor between monsters
    CHECK(upper.sees(sky));
    CHECK(sky.sees(upper));
    // Adjacent monsters.
    CHECK(upper.sees(adjacent));
    CHECK(adjacent.sees(upper));
    // distant monsters.
    CHECK(upper.sees(distant));
    CHECK(distant.sees(upper));
    // One intervening vertical tile and one intervening horizontal tile.
    CHECK(sky.sees(adjacent));
    CHECK(adjacent.sees(sky));
    // One intervening vertical tile and two intervening horizontal tiles.
    CHECK(sky.sees(distant));
    CHECK(distant.sees(sky));
}

TEST_CASE("monsters_dont_see_through_vehicle_holes", "[vision]") {
    clear_all_state();
    calendar::turn = midday;
    move_player_out_of_the_way();
    const auto origin_abs = test_origin;

    get_map().add_vehicle(vproto_id("apc"), abs_to_bub(origin_abs), -45_degrees, 0, 0);
    get_map().build_map_cache(0);

    const auto mon_origin_abs = origin_abs + tripoint_rel_ms(-2, 1, 0);

    monster& inside = spawn_test_monster("mon_zombie", abs_to_bub(mon_origin_abs));

    const auto second_origin_abs = mon_origin_abs + tripoint_north_west;

    monster& outside = spawn_test_monster("mon_zombie", abs_to_bub(second_origin_abs));

    CHECK(!inside.sees(outside));
    CHECK(!outside.sees(inside));
}

/// Checks that a nemesis (the relentless hulk) goes after the player across the reality bubble.
/// The test nemesis has the vision of the relentless hulk: 50 tiles by day and 8 tiles by night,
/// less than the bubble radius. Put it 58 tiles from the player on open ground, at noon and at
/// midnight. Expect the player's tile as the goal of its plan.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/9553
TEST_CASE("sets_the_player_as_the_goal_of_a_nemesis_58_tiles_away", "[vision][nemesis]") {
    clear_all_state();
    set_time(calendar::turn_zero + 7_days + time_duration::from_hours(GENERATE(12, 24)));
    const auto player_pos = g->u.bub_pos();
    const auto& nemesis =
        spawn_test_monster("mon_test_nemesis", player_pos + tripoint_rel_ms(-58, 0, 0));
    CHECK(nemesis.compute_plan().goal == player_pos);
}
