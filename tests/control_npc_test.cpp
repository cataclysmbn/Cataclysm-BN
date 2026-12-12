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

/// Checks the update time and dimension of a body that the avatar releases.
/// The avatar controls a follower for 6 hours and then returns. The follower gets its own persona
/// back from the shadow npc, with the update time from before the control. Before the fix, its
/// next NPC turn added 6 more hours of fatigue.
/// The follower's other dimension went to the shadow npc and came back with the return.
TEST_CASE("control_npc_does_not_update_the_released_body_twice", "[npc][control]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    follower.set_dimension(dimension_id("test_other_dimension"));
    you.control_npc(follower);
    calendar::turn += 6_hours;

    you.control_npc(follower);
    const auto fatigue = follower.get_fatigue();
    follower.npc_update_body();

    CHECK(follower.get_fatigue() == fatigue);
    CHECK(follower.get_dimension() == you.get_dimension());
    calendar::turn -= 6_hours;
}

/// Checks that body state moves with the body on control_npc: mutation category levels,
/// threshold state, the portal tap link, the worn weight cache and the horse ridden by the body.
/// Before the fix these stayed in the avatar object. Also checks that the grab ends, because the
/// grab type stays in the avatar.
TEST_CASE("control_npc_keeps_body_state_with_the_body", "[npc][control]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    auto& horse = spawn_test_monster("mon_horse", you.bub_pos() + point_north);
    you.mount_creature(horse);
    const auto ursine = mutation_category_id("URSINE");
    you.mutation_category_level[ursine] = 50;
    you.thresh_category = ursine;
    you.thresh_tier = 1;
    you.bio_portal_tap_linked = true;
    you.wear_item(item::spawn("test_longshirt"));
    you.cached_weight_carried();
    you.grab(OBJECT_VEHICLE, tripoint_rel_ms(1, 0, 0));

    you.control_npc(follower);

    CHECK_FALSE(you.mutation_category_level.contains(ursine));
    CHECK(follower.mutation_category_level[ursine] == 50);
    CHECK_FALSE(you.crossed_threshold());
    CHECK(follower.crossed_threshold());
    CHECK(follower.thresh_tier == 1);
    CHECK_FALSE(you.bio_portal_tap_linked);
    CHECK(follower.bio_portal_tap_linked);
    CHECK(you.cached_weight_carried() == you.weight_carried());
    CHECK(follower.cached_weight_carried() == follower.weight_carried());
    CHECK(you.get_grab_type() == OBJECT_NONE);
    CHECK(you.grab_point == tripoint_rel_ms::zero());
    CHECK(horse.mounted_player == &follower);
}

/// Checks that the avatar keeps its mission after control_npc.
/// The character id moves with the body, so the mission had the id of the released body.
/// The failed mission must move to the failed list of the avatar.
TEST_CASE("control_npc_keeps_missions_assigned_to_the_avatar", "[npc][control][mission]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& follower = spawn_follower(you.bub_pos() + point_east * 2);
    const auto guard = control_npc_guard(follower);
    // A test run with only this case leaves the avatar without an id.
    you.setID(g->assign_npc_id(), true);
    auto& giver = spawn_npc(you.bub_pos() + point_west * 2, "test_talker");
    auto* miss = mission::reserve_new(mission_type_id("MISSION_GET_ANTIBIOTICS"), giver.getID());
    REQUIRE(miss != nullptr);
    miss->assign(you);

    you.control_npc(follower);
    CHECK(miss->get_assigned_player_id() == you.getID());
    miss->fail();

    CHECK(you.get_active_missions().empty());
    CHECK(you.get_failed_missions().size() == 1);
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

/// Checks that an NPC saves and loads focus, vehicle control and the portal tap link.
/// These move with the body, so an NPC can hold them after control_npc.
TEST_CASE("npc_saves_body_state_of_a_former_avatar", "[npc]") {
    clear_all_state();
    auto& follower = spawn_follower(get_avatar().bub_pos() + point_east * 2);
    follower.focus_pool = 42;
    follower.controlling_vehicle = true;
    follower.bio_portal_tap_linked = true;
    follower.bio_portal_tap_pos = tripoint_abs_ms(1, 2, 0);

    auto loaded = npc();
    deserialize(loaded, serialize(follower));

    CHECK(loaded.focus_pool == 42);
    CHECK(loaded.controlling_vehicle);
    CHECK(loaded.bio_portal_tap_linked);
    CHECK(loaded.bio_portal_tap_pos == tripoint_abs_ms(1, 2, 0));
}

/// Checks that an NPC gets its mutation category levels back on load. The levels move with the
/// body on control_npc, but NPCs did not compute them on load. An avatar that returned to a
/// loaded body had no levels until its next mutation.
TEST_CASE("npc_computes_mutation_category_levels_on_load", "[npc][mutations]") {
    clear_all_state();
    auto& follower = spawn_follower(get_avatar().bub_pos() + point_east * 2);
    follower.set_mutation(trait_id("TEST_CATEGORY_MUTATION"));
    follower.set_highest_cat_level();
    REQUIRE_FALSE(follower.mutation_category_level.empty());

    auto loaded = npc();
    deserialize(loaded, serialize(follower));

    CHECK(loaded.mutation_category_level == follower.mutation_category_level);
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
