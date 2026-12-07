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

/// After the reality bubble shrinks, its edge monsters are despawned into the
/// overmap and become horde population. Without suppression they would
/// immediately re-funnel into the bubble when it regrows and reappear right at
/// the new edge, so on_bubble_resized() suppresses funnel spawning for a while;
/// tests can override the deadline.
TEST_CASE("horde funnel spawning is suppressed after a bubble shrink", "[horde_spawn]") {
    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::on_bubble_resized();
    CHECK(horde_spawning::suppressed());

    // Deadline reached: spawning resumes.
    horde_spawning::set_suppressed_until(calendar::turn);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());
}

/// A long activity outlasts the suppression started by its bubble shrink, so the
/// regrow must restart it. Shrinks the bubble, moves the clock past the first
/// deadline, then regrows and checks that hordes are suppressed again.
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

/// Horde members that find no free tile must stay in the horde instead of being
/// deleted. Walls off all but the west column of a submap, spawns a horde larger
/// than that column and counts placed plus waiting monsters, twice, to also show
/// that a second spawn neither loses nor duplicates any.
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
    // The outside cache of a level reads the levels above it, which earlier tests
    // may have left stale. invalidate_map_cache alone keeps the per-submap
    // outside values, so mark those dirty too, for the whole column.
    for (int z = OVERMAP_HEIGHT; z >= 0; --z) {
        here.invalidate_map_cache(z);
        here.set_outside_cache_dirty(z);
    }
    here.build_map_cache(0, true);
    // Without this the horde would have nowhere to spawn at all.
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

    here.spawn_monsters(true);
    CHECK(count_placed() + static_cast<int>(horde->monsters.size()) == total);

    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();
}
