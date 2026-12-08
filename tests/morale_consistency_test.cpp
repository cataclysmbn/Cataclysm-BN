#include "calendar.h"
#include "catch/catch.hpp"
#include "morale.h"
#include "morale_types.h"
#include "npc.h"
#include "options_helpers.h"

TEST_CASE("player_morale_from_effects_consistent", "[morale][effect][slow]") {
    npc dummy;
    dummy.add_effect(efftype_id("test_high"), 1_minutes);
    const time_point start = calendar::turn_zero;
    const time_point end = start + 2_minutes;
    const time_duration tick_size = 1_turns;
    // As in game::do_turn
    for (time_point t = start; t < end; t += tick_size) {
        dummy.process_turn();
        dummy.process_items();
        if (to_turns<int>(t - start) % to_turns<int>(10_turns) == 0) { dummy.update_morale(); }
        if (to_turns<int>(t - start) % to_turns<int>(9_turns) == 0) {
            REQUIRE(dummy.check_and_recover_morale());
        }
    }
}

/// Checks that morale stays consistent when HP loss raises pain under the "Chronic pain" option.
/// With chronic pain, a hurt body part gives pain.
/// Before the fix, the player got "player_morale::perceived_pain is inconsistent" after a 1 HP cut
/// from rubble, because morale got the pain value from before the HP loss.
/// The test deals 1 cut damage to the left foot and 1 damage to all body parts (hurtall) 20 times
/// each and checks morale after each hit.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/6692
TEST_CASE("keeps_morale_consistent_when_damage_raises_chronic_pain", "[morale]") {
    const auto chronic_pain = override_option("CHRONIC_PAIN", "true");
    npc dummy;
    for (auto i = 0; i < 20; i++) {
        dummy.apply_damage(nullptr, bodypart_id("foot_l"), 1);
        REQUIRE(dummy.check_and_recover_morale());
        dummy.hurtall(1, nullptr);
        REQUIRE(dummy.check_and_recover_morale());
    }
}

/// Checks that morale stays consistent when adrenaline ends.
/// Adrenaline sets perceived pain to 0. Before the fix, morale kept 0 after adrenaline was
/// removed, and the player got "player_morale::perceived_pain is inconsistent".
/// The test gives 20 pain, adds and removes adrenaline, and checks morale.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5597
TEST_CASE("keeps_morale_consistent_when_adrenaline_ends", "[morale]") {
    npc dummy;
    dummy.set_pain(20);
    dummy.add_effect(efftype_id("adrenaline"), 1_minutes);
    REQUIRE(dummy.get_perceived_pain() == 0);
    dummy.remove_effect(efftype_id("adrenaline"));
    REQUIRE(dummy.get_perceived_pain() > 0);
    CHECK(dummy.check_and_recover_morale());
}
