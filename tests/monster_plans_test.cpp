#include "avatar.h"
#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "game.h"
#include "game/monster_food_lure.h"
#include "game/monster_plans.h"
#include "map/map.h"
#include "map_helpers.h"
#include "monster.h"
#include "rng.h"
#include "state_helpers.h"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

/// Input of plan_aggro().
struct plan_aggro_options {
    const std::vector<monster*>& monsters;
    const std::vector<food_lure::lure_tile>& lure_tiles;
    bool parallel = false;
};

/// Whether each monster in `opts.monsters` gets angry at the avatar in its plan.
auto plan_aggro(const plan_aggro_options& opts) -> std::vector<bool> {
    // Empty snapshots, so that no plan reads the creature tracker from a worker thread.
    const auto npcs = std::vector<npc*>{};
    const auto factions = monster::faction_snap_t{};
    const auto hostile = monster::hostile_fac_map_t{};
    const auto plans = compute_monster_plans({
        .monsters = opts.monsters,
        .context = {&opts.monsters, &npcs, &factions, &hostile, &opts.lure_tiles},
        .seed = 1,
        .parallel = opts.parallel,
    });
    return plans | std::views::transform([](const auto& plan) {
               return std::ranges::contains(plan.aggro_triggers, std::string_view("proximity"));
           })
         | std::ranges::to<std::vector<bool>>();
}

} // namespace

/// A mon_test_angry_when_close (a copy of the soldier ant) within 5 tiles of the avatar gets angry
/// with a chance of (anger + 5) in 100, and the plan draws this chance. The test puts 16 of them 2
/// or 3 tiles from the avatar. It plans for them on this thread, on the thread pool with one ant
/// per chunk, and on a new thread with another engine seed. It checks that each ant gets angry in
/// all three plans or in none. Each thread draws from its own engine, so the plan of a monster
/// must not depend on the thread that computes it. The new thread runs also when the thread pool
/// has no workers.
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

    const auto restore_chunk = restore_on_out_of_scope(monster_plan_chunk_size);
    monster_plan_chunk_size = 1;
    const auto lure_tiles = food_lure::collect_lure_tiles(get_map(), ants);
    const auto serial = plan_aggro({.monsters = ants, .lure_tiles = lure_tiles});
    REQUIRE(std::ranges::contains(serial, true));
    REQUIRE(std::ranges::contains(serial, false));
    CHECK(plan_aggro({.monsters = ants, .lure_tiles = lure_tiles, .parallel = true}) == serial);
    auto other_thread = std::vector<bool>{};
    std::thread([&]() {
        rng_set_worker_seed(7);
        other_thread = plan_aggro({.monsters = ants, .lure_tiles = lure_tiles});
    }).join();
    CHECK(other_thread == serial);
}

/// The budget of monster turns keeps the monsters nearest to the avatar, and sort_by_distance puts
/// them first. std::ranges::sort may put monsters at the same distance in another order with
/// another standard library, and a sort by distance and address gives another order in each run.
/// The test sorts 40 entries with 4 distances. Their monsters lie in memory in the reverse order of
/// the entries. It checks that the entries at each distance keep the order of the input.
TEST_CASE("keeps_the_order_of_monsters_at_the_same_distance", "[monster]") {
    auto monsters = std::vector<monster>(40);
    auto entries = std::vector<std::pair<int, monster*>>{};
    for (auto i = 0; i < 40; ++i) { entries.emplace_back(3 - i % 4, &monsters[39 - i]); }
    auto expected = std::vector<std::pair<int, monster*>>{};
    for (auto distance = 0; distance < 4; ++distance) {
        std::ranges::copy_if(entries, std::back_inserter(expected), [&](const auto& entry) {
            return entry.first == distance;
        });
    }

    sort_by_distance(entries);
    CHECK(entries == expected);
}
