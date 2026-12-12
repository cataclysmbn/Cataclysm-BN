#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "game.h"
#include "game/bodypart.h"
#include "game/monster_food_lure.h"
#include "item.h"
#include "map/map.h"
#include "map_helpers.h"
#include "monster.h"
#include "monster_plan.h"
#include "mtype.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>
#include <cstdlib>
#include <ranges>
#include <vector>

namespace {

const auto effect_mon_feeding = efftype_id("mon_feeding");
const auto effect_well_fed = efftype_id("well_fed");

/// Far from the avatar so that wild animals do not notice the player.
const auto mon_pos = tripoint_bub_ms(20, 20, 0);
const auto food_pos = mon_pos + tripoint_rel_ms(4, 0, 0);

auto prepare_daylight_map() -> void {
    clear_all_state();
    move_player_out_of_the_way();
    // Also rebuilds the light map; setting calendar::turn alone leaves the map dark.
    set_time(calendar::turn_zero + 12_hours);
}

auto place_food(const tripoint_bub_ms& pos, const std::string& id) -> void {
    get_map().add_item(pos, item::spawn(itype_id(id)));
}

auto has_item_at(const tripoint_bub_ms& pos, const std::string& id) -> bool {
    for (const item* it : get_map().i_at(pos)) {
        if (it->typeId() == itype_id(id)) { return true; }
    }
    return false;
}

/// Runs one monster action through the same plan/decide/execute path the game uses.
auto act(monster& mon) -> void {
    mon.set_moves(100);
    mon.move();
}

/// Plans on the turn on which the monster scans its surroundings for food.
auto search_plan(const monster& mon) -> monster_plan_t {
    while (!food_lure::is_search_turn(mon)) { calendar::turn += 1_turns; }
    return mon.compute_plan();
}

} // namespace

TEST_CASE("wild_animal_walks_to_food_it_eats", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);

    SECTION("food outside its diet is ignored") {
        place_food(food_pos, "cattlefodder");
        CHECK(search_plan(weasel).goal != food_pos);
    }
    SECTION("food in its diet becomes the goal") {
        place_food(food_pos, "meat");
        CHECK(search_plan(weasel).goal == food_pos);
    }
    SECTION("a well fed animal ignores food") {
        place_food(food_pos, "meat");
        weasel.add_effect(effect_well_fed, 1_hours);
        CHECK(search_plan(weasel).goal != food_pos);
    }
    SECTION("food beyond the lure radius is ignored") {
        const auto too_far = mon_pos + tripoint_rel_ms(food_lure::lure_radius + 1, 0, 0);
        place_food(too_far, "meat");
        CHECK(search_plan(weasel).goal != too_far);
    }
}

TEST_CASE("pet_food_draws_a_domestic_animal_without_a_diet", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& bee = spawn_test_monster("mon_bee", mon_pos);
    REQUIRE(bee.type->diet.empty());
    place_food(food_pos, "honeycomb");

    CHECK(search_plan(bee).goal == food_pos);
}

TEST_CASE("food_out_of_reach_is_no_lure", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);
    const auto next_pos = mon_pos + tripoint_rel_ms(1, 0, 0);

    SECTION("food on furniture that cannot be walked on is ignored") {
        get_map().furn_set(food_pos, furn_str_id("f_rack"));
        REQUIRE(get_map().impassable(food_pos));
        place_food(food_pos, "meat");
        CHECK(search_plan(weasel).goal != food_pos);
    }
    SECTION("food in a sealed container, such as a planted seed, is ignored") {
        // Planting puts the seed down first, then sets the plant furniture over it.
        place_food(next_pos, "meat");
        get_map().furn_set(next_pos, furn_str_id("f_plant_seed"));
        REQUIRE(get_map().passable(next_pos));
        REQUIRE(has_item_at(next_pos, "meat"));
        CHECK(search_plan(weasel).goal != next_pos);
    }
    SECTION("food in a container is not seen from a distance") {
        get_map().furn_set(food_pos, furn_str_id("f_cupboard"));
        place_food(food_pos, "meat");
        CHECK(search_plan(weasel).goal != food_pos);
    }
    SECTION("food in a container is seen from next to it") {
        get_map().furn_set(next_pos, furn_str_id("f_cupboard"));
        place_food(next_pos, "meat");
        CHECK(search_plan(weasel).goal == next_pos);
    }
}

/// Checks that a monster searches once per period while it walks across an overmap tile border.
/// Puts the weasel 1 tile before the border for 22 turns, then 1 tile after it for 38 turns, with
/// food 3 tiles past the border. Expects the lure scan to find the food on search turns only, and
/// 15 turns between search turns, also across the border.
TEST_CASE("food_search_runs_once_per_period", "[monster][food_lure]") {
    namespace ranges = std::ranges;
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);
    const auto to_border = 24 - weasel.abs_pos().x() % 24;
    const auto before_border = mon_pos + tripoint_rel_ms(to_border - 1, 0, 0);
    const auto after_border = mon_pos + tripoint_rel_ms(to_border, 0, 0);
    const auto food = after_border + tripoint_rel_ms(3, 0, 0);
    place_food(food, "meat");
    auto critters = std::vector<monster*>{&weasel};
    const auto finds_food = [&]() {
        const auto tiles = food_lure::collect_lure_tiles(get_map(), critters);
        return ranges::contains(tiles, food, &food_lure::lure_tile::pos);
    };

    weasel.setpos(before_border);
    const auto omt_before = project_to<coords::omt>(weasel.abs_pos());
    weasel.setpos(after_border);
    REQUIRE(project_to<coords::omt>(weasel.abs_pos()) != omt_before);

    auto search_turns = std::vector<int>{};
    for (auto i = 0; i < 60; ++i) {
        weasel.setpos(i < 22 ? before_border : after_border);
        const auto searching = food_lure::is_search_turn(weasel);
        if (searching) { search_turns.push_back(i); }
        CHECK(finds_food() == searching);
        calendar::turn += 1_turns;
    }
    REQUIRE(search_turns.size() >= 3);
    for (auto i = 1U; i < search_turns.size(); ++i) {
        CHECK(search_turns[i] - search_turns[i - 1] == food_lure::search_period);
    }

    // Between searches, the goal it already walks toward stays known.
    while (food_lure::is_search_turn(weasel)) { calendar::turn += 1_turns; }
    weasel.set_goal(food);
    CHECK(finds_food());
}

/// Checks that two monsters in one overmap tile search on different turns. Adds two test monsters
/// 1 tile apart through the creature tracker. Expects one search turn each in 15 turns, and not
/// the same turn.
TEST_CASE("spreads_monsters_in_one_overmap_tile_over_the_period", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& first = spawn_test_monster("mon_test_bash", mon_pos);
    auto& second = spawn_test_monster("mon_test_bash", mon_pos + tripoint_rel_ms(0, 1, 0));
    REQUIRE(project_to<coords::omt>(first.abs_pos()) == project_to<coords::omt>(second.abs_pos()));
    auto first_turns = std::vector<int>{};
    auto second_turns = std::vector<int>{};
    for (auto i = 0; i < food_lure::search_period; ++i) {
        if (food_lure::is_search_turn(first)) { first_turns.push_back(i); }
        if (food_lure::is_search_turn(second)) { second_turns.push_back(i); }
        calendar::turn += 1_turns;
    }
    REQUIRE(first_turns.size() == 1);
    REQUIRE(second_turns.size() == 1);
    CHECK(first_turns != second_turns);
}

/// Checks that the search turn does not depend on the address of the monster. Eight copies of one
/// test monster at one position differ only in their address. A replay of the same session has
/// other addresses, so a search turn that depends on the address gives a food goal on another turn.
TEST_CASE("gives_copies_of_a_monster_the_same_search_turn", "[monster][food_lure]") {
    const auto restore_turn = restore_on_out_of_scope(calendar::turn);
    clear_all_state();
    const auto copies = std::vector<monster>(8, monster(mtype_id("mon_test_bash"), mon_pos));
    for (auto i = 0; i < food_lure::search_period; ++i) {
        const auto searching = food_lure::is_search_turn(copies.front());
        const auto same_turn = [&](const auto& mon) {
            return food_lure::is_search_turn(mon) == searching;
        };
        CHECK(std::ranges::all_of(copies, same_turn));
        calendar::turn += 1_turns;
    }
}

/// Checks that each food tile enters the snapshot once. The weasel heads for cattle fodder, which
/// it does not eat, so it searches its surroundings on a turn that is not its search turn. The
/// fodder tile is its goal and lies in the searched area. A second entry would use up one of the
/// eight sight checks of a search.
TEST_CASE("food_tile_enters_the_snapshot_once", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);
    place_food(food_pos, "cattlefodder");
    weasel.set_goal(food_pos);
    weasel.heading_to_food = true;
    while (food_lure::is_search_turn(weasel)) { calendar::turn += 1_turns; }
    const auto critters = std::vector<monster*>{&weasel};
    const auto tiles = food_lure::collect_lure_tiles(get_map(), critters);
    CHECK(std::ranges::count(tiles, food_pos, &food_lure::lure_tile::pos) == 1);
}

/// The sort of food tiles by distance must keep the order of tiles at the same distance, because an
/// unstable sort orders them differently with each standard library. Puts flesh on the 24 tiles 3
/// tiles from a test monster, and expects the first of them in the snapshot that it sees as its
/// goal. Square distances keep all 24 tiles at distance 3.
TEST_CASE("picks_the_first_food_tile_of_the_nearest_ones", "[monster][food_lure]") {
    const auto restore_trigdist = restore_on_out_of_scope(trigdist);
    trigdist = false;
    prepare_daylight_map();
    auto& seeker = spawn_test_monster("mon_test_food_seeker", mon_pos);
    for (auto dx = -3; dx <= 3; ++dx) {
        for (auto dy = -3; dy <= 3; ++dy) {
            if (std::max(std::abs(dx), std::abs(dy)) == 3) {
                place_food(mon_pos + tripoint_rel_ms(dx, dy, 0), "test_rot_food");
            }
        }
    }
    while (!food_lure::is_search_turn(seeker)) { calendar::turn += 1_turns; }
    const auto critters = std::vector<monster*>{&seeker};
    const auto tiles = food_lure::collect_lure_tiles(get_map(), critters);
    REQUIRE(tiles.size() == 24);
    const auto nearest = tiles | std::views::take(food_lure::max_sight_checks);
    const auto first_seen = std::ranges::find_if(nearest, [&](const auto& tile) {
        return seeker.sees(tile.pos);
    });
    REQUIRE(first_seen != nearest.end());
    CHECK(food_lure::pick_lure_goal({.mon = seeker, .tiles = tiles}) == first_seen->pos);
}

TEST_CASE("animal_looks_again_when_its_food_is_gone", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);
    place_food(food_pos, "meat");
    weasel.apply_plan(search_plan(weasel));
    REQUIRE(weasel.heading_to_food);
    REQUIRE(weasel.move_target() == food_pos);

    get_map().i_clear(food_pos);
    const auto other_food = mon_pos + tripoint_rel_ms(0, 3, 0);
    place_food(other_food, "meat");
    while (food_lure::is_search_turn(weasel)) { calendar::turn += 1_turns; }

    CHECK(weasel.compute_plan().goal == other_food);
    auto critters = std::vector<monster*>{&weasel};
    const auto tiles = food_lure::collect_lure_tiles(get_map(), critters);
    CHECK(std::ranges::contains(tiles, other_food, &food_lure::lure_tile::pos));
}

TEST_CASE("flying_animal_comes_down_to_food", "[monster][food_lure]") {
    prepare_daylight_map();
    get_map().build_map_cache(1);
    auto& turkey = spawn_test_monster("mon_turkey", mon_pos + tripoint_rel_ms(0, 0, 1));
    REQUIRE(turkey.flies());
    place_food(food_pos, "wheat");

    CHECK(search_plan(turkey).goal == food_pos);
}

TEST_CASE("pets_do_not_seek_food", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& dog = spawn_test_monster("mon_dog", mon_pos);
    dog.make_pet();
    place_food(food_pos, "dogfood");

    CHECK(search_plan(dog).goal != food_pos);
}

TEST_CASE("eating_on_the_tile_feeds_without_taming", "[monster][food_lure]") {
    prepare_daylight_map();
    auto& weasel = spawn_test_monster("mon_weasel", mon_pos);
    place_food(mon_pos, "meat");

    act(weasel);
    REQUIRE(weasel.has_effect(effect_mon_feeding));
    CHECK(weasel.bub_pos() == mon_pos);

    SECTION("the meal finishes after the feeding time") {
        calendar::turn += food_lure::feeding_time;
        act(weasel);
        CHECK_FALSE(weasel.has_effect(effect_mon_feeding));
        CHECK(weasel.has_effect(effect_well_fed));
        CHECK_FALSE(has_item_at(mon_pos, "meat"));
    }
    SECTION("getting hurt interrupts the meal") {
        weasel.apply_damage(nullptr, bodypart_id("torso"), 1);
        CHECK_FALSE(weasel.has_effect(effect_mon_feeding));
        CHECK_FALSE(weasel.has_effect(effect_well_fed));
        CHECK(has_item_at(mon_pos, "meat"));
    }
    SECTION("losing the food interrupts the meal") {
        get_map().i_clear(mon_pos);
        act(weasel);
        CHECK_FALSE(weasel.has_effect(effect_mon_feeding));
        CHECK_FALSE(weasel.has_effect(effect_well_fed));
    }
}
