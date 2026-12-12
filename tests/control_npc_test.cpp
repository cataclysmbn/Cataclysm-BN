#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "faction.h"
#include "fstream_utils.h"
#include "game.h"
#include "game/mission.h"
#include "item.h"
#include "map_helpers.h"
#include "memory_fast.h"
#include "monster.h"
#include "npc.h"
#include "options_helpers.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

namespace {

const auto test_vitamin = vitamin_id("test_vitamin");

} // namespace

/// Checks that clear_all_state resets the avatar state that control_npc tests change: missions,
/// vitamins, mutation category levels, threshold, portal tap link and mount.
/// Before the reset, the avatar kept these in every later test.
TEST_CASE("clear_all_state_resets_the_avatar_state_from_control_npc_tests", "[npc][control]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto category = mutation_category_id("test_category");
    you.vitamin_mod(test_vitamin, -60);
    you.mutation_category_level[category] = 50;
    you.thresh_category = category;
    you.thresh_tier = 1;
    you.bio_portal_tap_linked = true;
    you.mounted_creature = make_shared_fast<monster>();

    clear_all_state();

    CHECK(you.vitamin_get(test_vitamin) == 0);
    CHECK(you.mutation_category_level.empty());
    CHECK_FALSE(you.crossed_threshold());
    CHECK(you.thresh_tier == 0);
    CHECK_FALSE(you.bio_portal_tap_linked);
    CHECK(you.mounted_creature == nullptr);
}
