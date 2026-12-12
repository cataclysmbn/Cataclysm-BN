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

const auto vitamin_c = vitamin_id("vitC");
const auto mutant_toxin = vitamin_id("mutant_toxin");
const auto test_vitamin = vitamin_id("test_vitamin");
const auto effect_test_vitamin_deficiency = efftype_id("test_vitamin_deficiency");

auto spawn_follower(const tripoint_bub_ms& pos) -> npc& {
    auto& follower = spawn_npc(pos, "test_talker");
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    g->add_npc_follower(follower.getID());
    return follower;
}

} // namespace

/// Checks that needs move with the controller when NO_NPC_FOOD is on.
/// NPC fatigue stops at 191 with this option, so a body that waited as an NPC came back at 191.
/// The avatar takes control with fatigue 150, sleep deprivation 300, vitamin C -100, a test vitamin
/// deficiency and 500 kcal more in the stomach. The new body must get these values and the
/// deficiency effect. The released body must get the stomach of the new body, vitamin C 0 and no
/// deficiency effect, and keep its mutagenic toxin of 50.
/// After the return, the avatar must keep its fatigue of 100.
TEST_CASE("control_npc_moves_needs_with_the_controller_without_npc_needs", "[npc][control]") {
    clear_all_state();
    const auto no_npc_food = override_option("NO_NPC_FOOD", "true");
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    you.set_fatigue(150);
    you.set_sleep_deprivation(300);
    you.vitamin_set(vitamin_c, -100);
    you.vitamin_mod(test_vitamin, -60);
    you.vitamin_set(mutant_toxin, 50);
    you.stomach.mod_calories(500);
    follower.set_fatigue(0);
    follower.vitamin_set(vitamin_c, 0);
    follower.vitamin_set(mutant_toxin, 0);
    const auto your_calories = you.stomach.get_calories();
    const auto follower_calories = follower.stomach.get_calories();

    you.control_npc(follower);
    CHECK(you.get_fatigue() == 150);
    CHECK(you.get_sleep_deprivation() == 300);
    CHECK(you.vitamin_get(vitamin_c) == -100);
    CHECK(follower.vitamin_get(vitamin_c) == 0);
    CHECK(you.has_effect(effect_test_vitamin_deficiency));
    CHECK_FALSE(follower.has_effect(effect_test_vitamin_deficiency));
    CHECK(you.vitamin_get(mutant_toxin) == 0);
    CHECK(follower.vitamin_get(mutant_toxin) == 50);
    CHECK(you.stomach.get_calories() == your_calories);
    CHECK(follower.stomach.get_calories() == follower_calories);
    CHECK(follower.get_fatigue() == 0);

    // Let the old body wait 6 hours as an NPC. Its fatigue stops at 191.
    follower.update_body(6_hours);
    you.set_fatigue(100);
    you.control_npc(follower);
    CHECK(you.get_fatigue() == 100);
}

/// Checks that a NO_NPC_FOOD NPC keeps vitamin C at 0 after 24 hours.
/// These NPCs absorb no vitamins from food, so vitamin use made them deficient.
TEST_CASE("npc_without_needs_keeps_vitamin_levels", "[npc]") {
    clear_all_state();
    const auto no_npc_food = override_option("NO_NPC_FOOD", "true");
    auto& follower = spawn_follower(get_avatar().bub_pos() + point_east * 2);
    follower.vitamin_set(vitamin_c, 0);

    follower.update_body(24_hours);

    CHECK(follower.vitamin_get(vitamin_c) == 0);
}

/// Checks the saved follower list of the avatar (the Character member) before and after
/// control_npc. After control_npc it must hold the released body and not the new body.
/// Before the fix an avatar member hid it, so the avatar saved an empty list.
TEST_CASE("control_npc_saves_the_followers_of_the_avatar", "[npc][control]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto& saved = static_cast<const Character&>(you).follower_ids;
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    auto& other = spawn_follower(you.bub_pos() + point_west * 2);
    CHECK(saved.contains(follower.getID()));
    CHECK(saved.contains(other.getID()));

    you.control_npc(follower);

    CHECK(saved.contains(follower.getID()));
    CHECK(saved.contains(other.getID()));
    CHECK_FALSE(saved.contains(you.getID()));
}

/// Checks that a saved follower who is no longer an ally does not come back on load.
/// Saves from before the fix hold a stale list. An NPC that left must not show up as a follower
/// in the saved list or in the game list.
TEST_CASE("validate_npc_followers_drops_saved_followers_who_left", "[npc]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    auto& stranger = spawn_npc(you.bub_pos() + point_west * 2, "test_talker");
    REQUIRE_FALSE(stranger.is_player_ally());
    g->add_npc_follower(stranger.getID());

    g->validate_npc_followers();

    CHECK(g->get_follower_list().contains(follower.getID()));
    CHECK_FALSE(g->get_follower_list().contains(stranger.getID()));
    CHECK_FALSE(you.follower_ids.contains(stranger.getID()));
}

/// Checks that control_npc keeps the vitamin levels with the bodies when NO_VITAMINS is on.
/// vitamin_get returns 0 then, so moving the levels set both bodies to 0.
/// The avatar has the test vitamin at -60. After control_npc with NO_VITAMINS, the released body
/// must still have -60 when vitamins are on again.
TEST_CASE("control_npc_keeps_vitamin_levels_with_no_vitamins", "[npc][control]") {
    clear_all_state();
    const auto no_npc_food = override_option("NO_NPC_FOOD", "true");
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    you.vitamin_mod(test_vitamin, -60);
    {
        const auto no_vitamins = override_option("NO_VITAMINS", "true");
        you.control_npc(follower);
    }

    CHECK(follower.vitamin_get(test_vitamin) == -60);
}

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
