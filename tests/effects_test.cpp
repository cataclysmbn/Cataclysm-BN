#include "avatar.h"
#include "catch/catch.hpp"
#include "effect.h"
#include "enchantments/enchantment.h"
#include "game/bodypart.h"
#include "type_id.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <utility>

static const efftype_id effect_adrenaline("adrenaline");
static const efftype_id effect_adrenaline_comedown("adrenaline_comedown");
static const efftype_id effect_test_juggling_l1("test_juggling_l1");
static const efftype_id effect_test_juggling_l2("test_juggling_l2");
static const efftype_id effect_test_juggling_r1("test_juggling_r1");
static const efftype_id effect_test_juggling_r2("test_juggling_r2");
static const efftype_id effect_test_merged_enchantments("test_merged_enchantments");
static const efftype_id effect_test_chance_bot_base("test_chance_bot_base");
static const efftype_id effect_test_chance_bot_scaling("test_chance_bot_scaling");
static const efftype_id effect_test_chance_bot_guaranteed("test_chance_bot_guaranteed");
static const auto effect_test_hurt_heal = efftype_id("test_hurt_heal");

static const enchantment_value_id enchantment_value_DEXTERITY("DEXTERITY");
static const enchantment_value_id enchantment_value_INTELLIGENCE("INTELLIGENCE");
static const enchantment_value_id enchantment_value_PERCEPTION("PERCEPTION");
static const enchantment_value_id enchantment_value_STRENGTH("STRENGTH");

TEST_CASE("Adrenaline decays into adrenaline comedown") {
    REQUIRE(effect_adrenaline.is_valid());
    REQUIRE(effect_adrenaline->get_effects_on_remove().size() == 1);
    avatar dummy;
    dummy.add_effect(effect_adrenaline, 0_turns);
    REQUIRE(dummy.has_effect(effect_adrenaline));
    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_adrenaline));
    CHECK(dummy.has_effect(effect_adrenaline_comedown));
    const effect& e = dummy.get_effect(effect_adrenaline_comedown);
    auto on_remove = effect_adrenaline->get_effects_on_remove().front();
    CHECK(to_turns<int>(e.get_duration()) == to_turns<int>(on_remove.duration));
}

TEST_CASE("Removed adrenaline still triggers adrenaline comedown") {
    REQUIRE(effect_adrenaline.is_valid());
    REQUIRE(effect_adrenaline->get_effects_on_remove().size() == 1);
    avatar dummy;
    dummy.add_effect(effect_adrenaline, 100_turns);
    REQUIRE(dummy.has_effect(effect_adrenaline));
    dummy.remove_effect(effect_adrenaline);
    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_adrenaline));
    REQUIRE(dummy.has_effect(effect_adrenaline_comedown));
    const effect& e = dummy.get_effect(effect_adrenaline_comedown);
    auto on_remove = effect_adrenaline->get_effects_on_remove().front();
    CHECK(to_turns<int>(e.get_duration()) == to_turns<int>(on_remove.duration));
}

TEST_CASE("Effect body part switching and inheritance on decay works as expected") {
    REQUIRE(effect_test_juggling_l1.is_valid());
    avatar dummy;
    dummy.add_effect(effect_test_juggling_l1, 0_seconds, body_part_hand_l);
    REQUIRE(dummy.has_effect(effect_test_juggling_l1));

    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_test_juggling_l1));
    CHECK(dummy.has_effect(effect_test_juggling_r1, body_part_hand_r));

    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_test_juggling_r1));
    CHECK(dummy.has_effect(effect_test_juggling_r2, body_part_hand_r));

    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_test_juggling_r2));
    CHECK(dummy.has_effect(effect_test_juggling_l2, body_part_hand_l));

    dummy.process_effects();
    CHECK(!dummy.has_effect(effect_test_juggling_l2));
    CHECK(dummy.has_effect(effect_test_juggling_l1, body_part_hand_l));
}

TEST_CASE("Effect enchantments with matching conditions are merged on load") {
    // Enchantments raising different values still merge when their conditions match.
    REQUIRE(effect_test_merged_enchantments.is_valid());

    avatar dummy;
    dummy.add_effect(effect_test_merged_enchantments, 1_hours);
    auto& e = dummy.get_effect(effect_test_merged_enchantments);

    SECTION("base enchantments are merged into one") {
        const auto enchantments = e.get_enchantments();
        REQUIRE(enchantments.size() == 1);
        CHECK(enchantments.front().get_value_add(enchantment_value_STRENGTH) == 1);
        CHECK(enchantments.front().get_value_add(enchantment_value_DEXTERITY) == 2);
    }

    SECTION("scaling enchantments are merged and loaded") {
        e.set_intensity(3);
        const auto enchantments = e.get_enchantments();
        REQUIRE(enchantments.size() == 2);
        CHECK(enchantments.back().get_value_add(enchantment_value_PERCEPTION) == 2);
        CHECK(enchantments.back().get_value_add(enchantment_value_INTELLIGENCE) == 4);
    }
}

TEST_CASE("Effect chances return top / bot where chance_bot is defined") {
    REQUIRE(effect_test_chance_bot_base.is_valid());
    REQUIRE(effect_test_chance_bot_scaling.is_valid());
    REQUIRE(effect_test_chance_bot_guaranteed.is_valid());

    avatar dummy;

    SECTION("chance_bot_base @ intensity 1 probability is 2/10") {
        dummy.add_effect(effect_test_chance_bot_base, 1_hours);
        dummy.get_effect(effect_test_chance_bot_base).set_intensity(1);
        CHECK(
            dummy.get_effect(effect_test_chance_bot_base).get_percentage("PAIN", 0) == Approx(20));
    }

    SECTION("chance_bot_base @ intensity 2 probability is 4/10") {
        dummy.add_effect(effect_test_chance_bot_base, 1_hours);
        dummy.get_effect(effect_test_chance_bot_base).set_intensity(2);
        CHECK(
            dummy.get_effect(effect_test_chance_bot_base).get_percentage("PAIN", 0) == Approx(40));
    }

    SECTION("chance_bot_scaling @ intensity 1 falls back to one_in(top)") {
        dummy.add_effect(effect_test_chance_bot_scaling, 1_hours);
        dummy.get_effect(effect_test_chance_bot_scaling).set_intensity(1);
        CHECK(dummy.get_effect(effect_test_chance_bot_scaling).get_percentage("PAIN", 0)
              == Approx(50));
    }

    SECTION("chance_bot_scaling @ intensity 2 probability is 2/10") {
        dummy.add_effect(effect_test_chance_bot_scaling, 1_hours);
        dummy.get_effect(effect_test_chance_bot_scaling).set_intensity(2);
        CHECK(dummy.get_effect(effect_test_chance_bot_scaling).get_percentage("PAIN", 0)
              == Approx(20));
    }

    SECTION("activated() fires on every roll when chance equals chance_bot") {
        // pain_chance equals pain_chance_bot, so every roll should fire
        dummy.add_effect(effect_test_chance_bot_guaranteed, 1_hours);
        const effect& e = dummy.get_effect(effect_test_chance_bot_guaranteed);
        int fired = 0;
        for (int i = 0; i < 50; ++i) {
            if (e.activated(calendar::turn, "PAIN", 0, false, 1.0)) { fired++; }
        }
        CHECK(fired == 50);
    }
}

/// Checks torso HP and pain after the avatar gets an effect with a negative "hurt" value.
/// The test effect heals 10 HP. The avatar has 20 pain.
/// Torso at full HP: expect full HP. Torso 15 HP below maximum: expect 5 HP below maximum.
/// In both cases, expect 15 pain, because a heal of 10 HP removes 5 pain.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/3985
TEST_CASE("caps_negative_hurt_heal_at_max_hp_and_reduces_pain", "[effect]") {
    avatar dummy;
    const auto torso = bodypart_id("torso");
    const auto max_hp = dummy.get_part_hp_max(torso);
    const auto missing_hp = GENERATE(0, 15);
    dummy.set_part_hp_cur(torso, max_hp - missing_hp);
    dummy.set_pain(20);
    dummy.add_effect(effect_test_hurt_heal, 1_hours);
    CHECK(dummy.get_part_hp_cur(torso) == max_hp - std::max(0, missing_hp - 10));
    CHECK(dummy.get_pain() == 15);
}
