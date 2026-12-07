#include "../src/map/horde_spawning.h"
#include "../src/map/map.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "game_constants.h"
#include "mongroup.h"
#include "monster.h"
#include "overmap/overmapbuffer.h"
#include "state_helpers.h"

#include <algorithm>

/// A long activity outlasts the suppression started by its shrink.
TEST_CASE("horde funnel spawning is suppressed again when the bubble regrows", "[horde_spawn]") {
    clear_all_state();
    const auto old_turn = calendar::turn;
    const auto old_size = g_reality_bubble_size;

    g->resize_reality_bubble_to(old_size - 1);
    CHECK(horde_spawning::suppressed());
    calendar::turn += 1_hours;
    CHECK_FALSE(horde_spawning::suppressed());

    g->resize_reality_bubble_to(old_size);
    CHECK(horde_spawning::suppressed());

    calendar::turn = old_turn;
    clear_all_state();
}

/// Walls off all but the west column of a submap and spawns a horde too big for it.
TEST_CASE("horde members that do not fit stay in the horde", "[horde_spawn]") {
    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();
    auto& here = get_map();
    // Two submaps west of the avatar, so the avatar does not occupy a spawn tile.
    const auto target = tripoint_bub_sm(g_half_mapsize - 2, g_half_mapsize, 0);
    const auto target_abs = map_local_to_abs(here, target);
    const auto origin = project_to<coords::ms>(target);

    for (int x = 1; x < SEEX; ++x) {
        for (int y = 0; y < SEEY; ++y) {
            const auto wall = x == 1 || x == SEEX - 1 || y == 0 || y == SEEY - 1;
            here.ter_set(origin + tripoint(x, y, 0), ter_id(wall ? "t_wall" : "t_dirt"));
        }
        here.ter_set(origin + tripoint(0, x, 0), ter_id("t_dirt"));
    }
    here.ter_set(origin, ter_id("t_dirt"));
    // The outside cache reads the levels above, which earlier tests may have left stale.
    for (int z = OVERMAP_HEIGHT; z >= 0; --z) {
        here.invalidate_map_cache(z);
        here.set_outside_cache_dirty(z);
    }
    here.build_map_cache(0, true);
    REQUIRE(here.is_outside(origin + tripoint(0, SEEY / 2, 0)));

    ACTIVE_OVERMAP_BUFFER.get(project_remain<coords::om>(target_abs).quotient);
    for (auto* const existing : ACTIVE_OVERMAP_BUFFER.groups_at(target_abs)) { existing->clear(); }
    ACTIVE_OVERMAP_BUFFER.discard_monster_map(target_abs);

    constexpr auto total = 30;
    auto group = mongroup(mongroup_id("GROUP_ZOMBIE"), target_abs, 1, 0);
    group.horde = true;
    for (int i = 0; i < total; ++i) { group.monsters.emplace_back(mtype_id("mon_zombie")); }
    const auto* const horde = ACTIVE_OVERMAP_BUFFER.create_horde(group);
    REQUIRE(horde != nullptr);

    const auto count_placed = [] {
        return static_cast<int>(std::ranges::count_if(g->all_monsters(), [](const monster& m) {
            return m.type->id == mtype_id("mon_zombie");
        }));
    };

    here.spawn_monsters(true);
    const auto placed = count_placed();
    REQUIRE(placed > 0);
    REQUIRE(placed < total);
    CHECK(placed + static_cast<int>(horde->monsters.size()) == total);

    // A second spawn neither loses nor duplicates any.
    here.spawn_monsters(true);
    CHECK(count_placed() + static_cast<int>(horde->monsters.size()) == total);

    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();
}

namespace {

/// The walls run through the middle of submaps, so that no submap border is sealed.
auto build_yard_across_submaps(const bool with_gap) -> void {
    auto& here = get_map();
    const auto center = project_to<coords::ms>(tripoint_bub_sm(g_half_mapsize, g_half_mapsize, 0));
    const auto low = -SEEX / 2;
    const auto high = SEEX + SEEX / 2;
    for (int i = low; i <= high; ++i) {
        for (const auto& offset : {point(i, low), point(i, high), point(low, i), point(high, i)}) {
            here.ter_set(center + tripoint(offset.x, offset.y, 0), ter_id("t_wall"));
        }
    }
    if (with_gap) { here.ter_set(center + tripoint(low, SEEY / 2, 0), ter_id("t_dirt")); }
}

/// Sends a horde from three submaps east and returns how close, in submaps, it got.
auto closest_horde_approach() -> int {
    const auto target =
        map_local_to_abs(get_map(), tripoint_bub_sm(g_half_mapsize, g_half_mapsize, 0));
    const auto offset_at = [&](const int dx) { return target + tripoint_rel_sm(dx, 0, 0); };
    ACTIVE_OVERMAP_BUFFER.get(project_remain<coords::om>(target).quotient);
    for (int dx = 0; dx <= 3; ++dx) {
        for (auto* const existing : ACTIVE_OVERMAP_BUFFER.groups_at(offset_at(dx))) {
            existing->clear();
        }
    }

    auto group = mongroup(mongroup_id("GROUP_ZOMBIE"), offset_at(3), 1, 0);
    group.horde = true;
    group.horde_behaviour = "roam";
    group.monsters.emplace_back(mtype_id("mon_zombie"));
    group.target = target;
    group.interest = 100;
    REQUIRE(ACTIVE_OVERMAP_BUFFER.create_horde(group) != nullptr);

    auto closest = 3;
    for (int tick = 0; tick < 200 && closest > 0; ++tick) {
        // Moving copies the group, so look it up again every tick.
        for (int dx = 0; dx <= 3; ++dx) {
            for (auto* const horde : ACTIVE_OVERMAP_BUFFER.groups_at(offset_at(dx))) {
                closest = std::min(closest, dx);
                horde->set_target(target);
                horde->set_interest(100);
            }
        }
        ACTIVE_OVERMAP_BUFFER.move_hordes();
    }
    return closest;
}

} // namespace

TEST_CASE("hordes do not move behind walls that cross submaps", "[horde_spawn]") {
    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();

    SECTION("a sealed yard holds the horde on the submap the wall crosses") {
        build_yard_across_submaps(false);
        CHECK(closest_horde_approach() == 1);
    }
    SECTION("a gap in the wall lets the horde walk in") {
        build_yard_across_submaps(true);
        CHECK(closest_horde_approach() == 0);
    }

    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();
}
