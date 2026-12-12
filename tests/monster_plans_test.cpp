#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "game/monster_food_lure.h"
#include "game/monster_plans.h"
#include "map/map.h"
#include "map_helpers.h"
#include "monster.h"
#include "state_helpers.h"

#include <algorithm>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

namespace {

/// Whether each monster in @p monsters gets angry at the avatar in its plan.
auto plan_aggro(const std::vector<monster*>& monsters, const bool parallel) -> std::vector<bool> {
    const auto lure_tiles = food_lure::collect_lure_tiles(get_map(), monsters);
    const auto plans = compute_monster_plans({
        .monsters = monsters,
        .context = {&monsters, nullptr, nullptr, nullptr, &lure_tiles},
        .seed = 1,
        .parallel = parallel,
    });
    return plans | std::views::transform([](const auto& plan) {
               return std::ranges::contains(plan.aggro_triggers, std::string_view("proximity"));
           })
         | std::ranges::to<std::vector<bool>>();
}

} // namespace

/// A mon_test_angry_when_close (a copy of the soldier ant) within 5 tiles of the avatar gets angry
/// with a chance of (anger + 5) in 100, and the plan draws this chance. The test puts 16 of them 2
/// or 3 tiles from the avatar. It plans for them on one thread and on the thread pool, and checks
/// that each ant gets angry in both plans or in neither. A worker thread draws from its own engine,
/// so the plan of a monster must not depend on the thread that computes it.
TEST_CASE("gives_monster_plans_the_same_random_numbers_on_any_thread", "[monster]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);
    const auto center = tripoint_bub_ms(60, 60, 0);
    g->u.setpos(center);
    auto ants = std::vector<monster*>{};
    for (const auto x : {-3, -2, 2, 3}) {
        for (const auto y : {-3, -2, 2, 3}) {
            ants.push_back(
                &spawn_test_monster("mon_test_angry_when_close", center + point_rel_ms(x, y)));
        }
    }

    const auto serial = plan_aggro(ants, false);
    REQUIRE(std::ranges::contains(serial, true));
    REQUIRE(std::ranges::contains(serial, false));
    CHECK(plan_aggro(ants, true) == serial);
}

/// The budget of monster turns keeps the monsters nearest to the avatar, and sort_by_distance puts
/// them first. std::ranges::sort may put monsters at the same distance in another order with
/// another standard library. The test sorts 40 entries with 4 distances, and checks that the
/// entries at each distance keep the order of the input.
TEST_CASE("keeps_the_order_of_monsters_at_the_same_distance", "[monster]") {
    auto monsters = std::vector<monster>(40);
    auto entries = std::vector<std::pair<int, monster*>>{};
    for (auto i = 0; i < 40; ++i) { entries.emplace_back(3 - i % 4, &monsters[i]); }
    auto expected = entries;
    std::ranges::stable_sort(expected, {}, &std::pair<int, monster*>::first);

    sort_by_distance(entries);
    CHECK(entries == expected);
}
