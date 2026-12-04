#include "catch/catch.hpp"
#include "character/avatar.h"
#include "character/character.h"
#include "character/player.h"
#include "game/bodypart.h"
#include "game/calendar.h"
#include "state_helpers.h"
#include "utils/int_id.h"
#include "utils/options.h"
#include "utils/type_id.h"

#include <string>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

// Tests for Character healing, including:
//
// - Character::healing_rate
// - Character::healing_rate_medicine
//
// These functions return HP restored per turn, depending on:
//
// - rest quality (awake or sleeping)
// - traits like "Imperceptive Healer" and "Rapid Metabolism"
// - healthy value (hidden health stat)
// - effects ot being bandaged and/or disinfected

// Character::healing_rate floating-point `at_rest_quality` for awake/asleep states
static const float awake_rest = 0.0f;
static const float sleep_rest = 1.0f;

// Equivalent of one hit point per day, in turns (aka seconds)
static const float hp_per_day = 1.0f / 86400;

// Tolerance for error - below this amount, healing_rate rounds to 0
static const float tol = 0.000007f;
static const float zero = 0.0f;

// Healing effects
static const efftype_id effect_bandaged("bandaged");
static const efftype_id effect_disinfected("disinfected");

// Empty `dummy` of all traits, and give them a single trait with name `trait_name`
static void give_one_trait(player& dummy, const std::string trait_name) {
    const trait_id trait(trait_name);
    dummy.clear_mutations();
    dummy.toggle_trait(trait);
    REQUIRE(dummy.has_trait(trait));
}

// Return the Character's `healing_rate` at the given healthy value and rest quality.
static auto healing_rate_at_health(
    Character& dummy, const int healthy_value, const float rest_quality) -> float {
    dummy.set_healthy(healthy_value);
    return dummy.healing_rate(rest_quality);
}


// At baseline human defaults, with no treatment or traits, the character only heals while sleeping.
// Default as of this writing is is 0.0001, or 8.64 HP per day.
TEST_CASE("baseline healing rate with no healing traits", "[heal][baseline]") {
    clear_all_state();
    avatar dummy;

    // What is considered normal baseline healing rate comes from game_balance.json.
    const float normal = get_option<float>("PLAYER_HEALING_RATE");
    REQUIRE(normal > 1.0f * hp_per_day);

    // Ensure baseline hidden health stat
    REQUIRE(dummy.get_healthy() == 0);

    GIVEN("character with no healing traits") {
        dummy.clear_mutations();
        // Ensure there are no healing modifiers from traits/mutations
        REQUIRE(dummy.mutation_value("healing_resting") == 0.0f);
        REQUIRE(dummy.mutation_value("healing_awake") == 0.0f);

        THEN("healing rate is zero when awake") { CHECK(dummy.healing_rate(awake_rest) == zero); }

        THEN("healing rate is normal when asleep") {
            CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal, tol));
        }
    }
}

// Healing rate may be affected by any of several traits/mutations, and the effects vary depending
// on whether the character is asleep or awake.
TEST_CASE("traits and mutations affecting healing rate", "[heal][trait][mutation]") {
    clear_all_state();
    avatar dummy;

    // TODO: Include `healing_rate_medicine` for trait-related healing effects, since many of these
    // affect healing while awake (which can only happen there), or have such small effects as to be
    // unmeasurable for `healing_rate` (ex. Deterioration)

    // Normal healing rate from game_balance.json
    const float normal = get_option<float>("PLAYER_HEALING_RATE");
    REQUIRE(normal > 1.0f * hp_per_day);

    // Ensure baseline hidden health stat
    REQUIRE(dummy.get_healthy() == 0);

    // "Your flesh regenerates from wounds incredibly quickly."
    SECTION("Regeneration") {
        give_one_trait(dummy, "REGEN");

        REQUIRE(dummy.mutation_value("healing_awake") == 2.0f);
        REQUIRE(dummy.mutation_value("healing_resting") == 1.5f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * 2.0f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 4.5f, tol));
    }

    // "You require more resources than most, but heal more rapidly as well.
    // Provides weak regeneration even when not asleep."
    SECTION("Rapid Metabolism") {
        give_one_trait(dummy, "MET_RAT");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.2f);
        REQUIRE(dummy.mutation_value("healing_resting") == 0.5f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * 0.2f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 1.7f, tol));
    }

    // "Your flesh regenerates slowly, and you will regain HP even when not sleeping."
    SECTION("Very Fast Healer") {
        give_one_trait(dummy, "FASTHEALER2");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.66f);
        REQUIRE(dummy.mutation_value("healing_resting") == 0.5f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * 0.66f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 2.16f, tol));
    }

    // "You heal faster when sleeping and will even recover a small amount of HP when not sleeping."
    SECTION("Fast Healer") {
        give_one_trait(dummy, "FASTHEALER");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.20f);
        REQUIRE(dummy.mutation_value("healing_resting") == 0.5f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * 0.20f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 1.7f, tol));
    }

    // "You feel as though you are slowly weakening and your body heals slower."
    SECTION("Weakening") {
        give_one_trait(dummy, "ROT1");

        REQUIRE(dummy.mutation_value("healing_awake") == -0.1f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.1f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * -0.1f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.9f, tol));
    }

    // "You heal a little slower than most; sleeping will heal less HP."
    SECTION("Slow Healer") {
        give_one_trait(dummy, "SLOWHEALER");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.0f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.25f);

        CHECK(dummy.healing_rate(awake_rest) == zero);
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.75f, tol));
    }

    // "Your health recovery through sleeping is severely impaired and causes you to recover only a
    // third of usual HP."
    SECTION("Poor Healer") {
        give_one_trait(dummy, "SLOWHEALER2");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.0f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.66f);

        CHECK(dummy.healing_rate(awake_rest) == zero);
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.33f, tol));
    }

    // "You recover barely any health through sleeping - it will heal only one tenth of usual HP."
    SECTION("Imperceptive Healer") {
        give_one_trait(dummy, "SLOWHEALER3");

        REQUIRE(dummy.mutation_value("healing_awake") == 0.0f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.9f);

        CHECK(dummy.healing_rate(awake_rest) == zero);
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.10f, tol));
    }

    // "Your body is very slowly wasting away."
    SECTION("Deterioration") {
        give_one_trait(dummy, "ROT2");

        REQUIRE(dummy.mutation_value("healing_awake") == -0.2f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.2f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * -0.2f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.8f, tol));
    }

    // "Your body is slowly wasting away!"
    SECTION("Disintegration") {
        give_one_trait(dummy, "ROT3");

        REQUIRE(dummy.mutation_value("healing_awake") == -0.3f);
        REQUIRE(dummy.mutation_value("healing_resting") == -0.3f);

        CHECK_THAT(dummy.healing_rate(awake_rest), WithinAbs(normal * -0.3f, tol));
        CHECK_THAT(dummy.healing_rate(sleep_rest), WithinAbs(normal * 0.7f, tol));
    }
}

// The "hidden health" stat returned by Character::get_healthy ranges from [-200, 200] and
// influences healing rate significantly.
TEST_CASE("health effects on healing rate", "[heal][health]") {
    clear_all_state();
    avatar dummy;

    // Normal healing rate from game_balance.json
    const float normal = get_option<float>("PLAYER_HEALING_RATE");
    REQUIRE(normal > 1.0f * hp_per_day);

    SECTION("normal health gives normal healing when asleep") {
        CHECK_THAT(healing_rate_at_health(dummy, 0, sleep_rest), WithinAbs(normal, tol));
    }

    SECTION("bad health degrades healing when asleep") {
        // Poor health reduces healing linearly
        CHECK_THAT(healing_rate_at_health(dummy, -50, sleep_rest), WithinAbs(0.75f * normal, tol));
        CHECK_THAT(healing_rate_at_health(dummy, -100, sleep_rest), WithinAbs(0.5f * normal, tol));
        CHECK_THAT(healing_rate_at_health(dummy, -150, sleep_rest), WithinAbs(0.25f * normal, tol));
        // Worst possible health: no healing even while asleep!
        CHECK_THAT(healing_rate_at_health(dummy, -200, sleep_rest), WithinAbs(0.0f * normal, tol));
    }

    SECTION("good health improves healing when asleep") {
        // Good health increases healing linearly
        CHECK_THAT(healing_rate_at_health(dummy, 50, sleep_rest), WithinAbs(1.25f * normal, tol));
        CHECK_THAT(healing_rate_at_health(dummy, 100, sleep_rest), WithinAbs(1.5f * normal, tol));
        CHECK_THAT(healing_rate_at_health(dummy, 150, sleep_rest), WithinAbs(1.75f * normal, tol));
        // Best possible health: double healing!
        CHECK_THAT(healing_rate_at_health(dummy, 200, sleep_rest), WithinAbs(2.0f * normal, tol));
    }

    SECTION("health has no effect on healing while awake") {
        // Note: This only considers baseline healing without treatment or traits
        CHECK(healing_rate_at_health(dummy, -200, awake_rest) == zero);
        CHECK(healing_rate_at_health(dummy, -100, awake_rest) == zero);
        CHECK(healing_rate_at_health(dummy, 0, awake_rest) == zero);
        CHECK(healing_rate_at_health(dummy, 100, awake_rest) == zero);
        CHECK(healing_rate_at_health(dummy, 200, awake_rest) == zero);
    }
}

// Helper functions below are for `healing_rate_medicine` using bandaged/disinfected effects,
// using a local avatar instance to avoid any cross-contamination. Tests may be contagious!

// Return `healing_rate_medicine` for an untreated body part at a given rest quality
static auto untreated_rate(const std::string bp_name, const float rest_quality) -> float {
    avatar dummy;
    return dummy.healing_rate_medicine(rest_quality, bodypart_id(bp_name));
}

// Return `healing_rate_medicine` for a `bandaged` body part at a given rest quality
static auto bandaged_rate(const std::string bp_name, const float rest_quality) -> double {
    avatar dummy;
    const bodypart_str_id& bp = bodypart_str_id(bp_name);
    dummy.add_effect(effect_bandaged, 1_turns, bp);
    return dummy.healing_rate_medicine(rest_quality, bp);
}

// Return `healing_rate_medicine` for a `disinfected` body part at a given rest quality
static auto disinfected_rate(const std::string bp_name, const float rest_quality) -> double {
    avatar dummy;
    const bodypart_str_id& bp = bodypart_str_id(bp_name);
    dummy.add_effect(effect_disinfected, 1_turns, bp);
    return dummy.healing_rate_medicine(rest_quality, bp);
}

// Return `healing_rate_medicine` for a `bandaged` AND `disinfected` body part at a given rest
// quality
static auto together_rate(const std::string bp_name, const float rest_quality) -> double {
    avatar dummy;
    const bodypart_str_id& bp = bodypart_str_id(bp_name);
    dummy.add_effect(effect_bandaged, 1_turns, bp);
    dummy.add_effect(effect_disinfected, 1_turns, bp);
    return dummy.healing_rate_medicine(rest_quality, bp);
}

// Healing effects of bandages and disinfectant are calculated by Character::healing_rate_medicine.
//
// Without either treatment, healing_rate_medicine gives no healing for any body part, awake or
// asleep. Bandages or disinfectant alone will heal by 1-3 HP per day while awake, depending on body
// part. Both bandages and disinfectant together multiply this effect, giving 4-12 HP per day while
// awake. The torso gets the most benefit from treatment, while the head gets the least benefit.
// Healing rates from treatment are doubled while sleeping.
// *INDENT-OFF*
TEST_CASE("healing_rate_medicine with bandages and/or disinfectant", "[heal][bandage][disinfect]") {
    clear_all_state();
    // There are no healing effects from medicine if no medicine has been applied.
    SECTION("no bandages or disinfectant") {
        SECTION("awake") {
            CHECK(untreated_rate("head", awake_rest) == zero);
            CHECK(untreated_rate("arm_l", awake_rest) == zero);
            CHECK(untreated_rate("arm_r", awake_rest) == zero);
            CHECK(untreated_rate("leg_l", awake_rest) == zero);
            CHECK(untreated_rate("leg_r", awake_rest) == zero);
            CHECK(untreated_rate("torso", awake_rest) == zero);
        }

        SECTION("asleep") {
            CHECK(untreated_rate("head", sleep_rest) == zero);
            CHECK(untreated_rate("arm_l", sleep_rest) == zero);
            CHECK(untreated_rate("arm_r", sleep_rest) == zero);
            CHECK(untreated_rate("leg_l", sleep_rest) == zero);
            CHECK(untreated_rate("leg_r", sleep_rest) == zero);
            CHECK(untreated_rate("torso", sleep_rest) == zero);
        }
    }

    // Bandages heal 1-3 HP per day while awake, 2-6 HP per day while asleep
    SECTION("bandages only") {
        SECTION("awake") {
            constexpr double base_rate = 1.0;
            CHECK_THAT(bandaged_rate("head", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("arm_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("arm_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("leg_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("leg_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("torso", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }

        SECTION("asleep") {
            constexpr double base_rate = 2.0;
            CHECK_THAT(bandaged_rate("head", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("arm_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("arm_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("leg_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("leg_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(bandaged_rate("torso", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }
    }

    // Disinfectant heals 1-3 HP per day while awake, 2-6 HP per day while asleep
    SECTION("disinfectant only") {
        SECTION("awake") {
            constexpr double base_rate = 1.0;
            CHECK_THAT(disinfected_rate("head", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("arm_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("arm_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("leg_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("leg_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("torso", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }

        SECTION("asleep") {
            constexpr double base_rate = 2.0;
            CHECK_THAT(disinfected_rate("head", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("arm_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("arm_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("leg_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("leg_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(disinfected_rate("torso", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }
    }

    // Combined, healing is 4-12 HP per day while awake, 8-24 HP per day while asleep
    SECTION("bandages and disinfectant together") {
        SECTION("awake") {
            constexpr double base_rate = 1.0 * 4;
            CHECK_THAT(together_rate("head", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("arm_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("arm_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("leg_l", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("leg_r", awake_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("torso", awake_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }

        SECTION("asleep") {
            constexpr double base_rate = 2.0 * 4;
            CHECK_THAT(together_rate("head", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("arm_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("arm_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("leg_l", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("leg_r", sleep_rest),
                       WithinRel(base_rate * 1.0 * hp_per_day, 0.01));
            CHECK_THAT(together_rate("torso", sleep_rest),
                       WithinRel(base_rate * 0.75 * hp_per_day, 0.01));
        }
    }
}
