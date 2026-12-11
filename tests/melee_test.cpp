#include "../src/map/map.h"
#include "avatar.h"
#include "avatar_action.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "character_martial_arts.h"
#include "coordinates.h"
#include "creature.h"
#include "game.h"
#include "game/damage.h"
#include "game_constants.h"
#include "item.h"
#include "itype.h"
#include "map_helpers.h"
#include "martialarts.h"
#include "math/point.h"
#include "melee.h"
#include "monattack.h"
#include "monster.h"
#include "npc.h"
#include "player.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>
#include <cstddef>
#include <sstream>
#include <string>

static auto brute_probability(monster& attacker, Creature& target, const size_t iters) -> float {
    // Note: not using deal_melee_attack because it trains dodge, which causes problems here
    size_t hits = 0;
    for (size_t i = 0; i < iters; i++) {
        const int spread = attacker.hit_roll() - target.dodge_roll();
        if (spread > 0) { hits++; }
    }

    return static_cast<float>(hits) / iters;
}

static auto brute_probability(player& attacker, Creature& target, const size_t iters) -> float {
    const item& weapon = attacker.primary_weapon();
    const attack_statblock& attack = melee::default_attack(weapon);
    size_t hits = 0;
    for (size_t i = 0; i < iters; i++) {
        const int spread = attacker.hit_roll(weapon, attack) - target.dodge_roll();
        if (spread > 0) { hits++; }
    }

    return static_cast<float>(hits) / iters;
}

static auto brute_special_probability(monster& attacker, Creature& target, const size_t iters)
    -> float {
    size_t hits = 0;
    for (size_t i = 0; i < iters; i++) {
        if (!mattack::dodge_check(&attacker, &target)) { hits++; }
    }

    return static_cast<float>(hits) / iters;
}

static auto full_attack_details(const player& dude) -> std::string {
    const item& weapon = dude.primary_weapon();
    const attack_statblock& attack = melee::default_attack(weapon);
    std::stringstream ss;
    ss << "Details for " << dude.disp_name() << '\n';
    ss << "get_hit() == " << dude.get_hit() << '\n';
    ss << "get_melee() == " << dude.get_melee() << '\n';
    ss << "get_hit_weapon() == " << dude.get_hit_weapon(weapon, attack) << '\n';
    return ss.str();
}

inline auto percent_string(const float f) -> std::string {
    // Using stringstream for prettier precision printing
    std::stringstream ss;
    ss << 100.0f * f << "%";
    return ss.str();
}

static void check_near(float prob, const float expected, const float tolerance) {
    const float low = expected - tolerance;
    const float high = expected + tolerance;
    THEN("The chance to hit is between " + percent_string(low) + " and " + percent_string(high)) {
        REQUIRE(prob > low);
        REQUIRE(prob < high);
    }
}

static const int num_iters = 10000;

static auto dude_pos() -> tripoint_abs_ms { return test_origin; }

TEST_CASE("Character attacking a zombie", "[.melee]") {
    monster zed(mtype_id("mon_zombie"));
    INFO("Zombie has get_dodge() == " + std::to_string(zed.get_dodge()));

    SECTION("8/8/8/8, no skills, unarmed") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        const float prob = brute_probability(dude, zed, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.6f, 0.1f);
    }

    SECTION("8/8/8/8, 3 all skills, two-by-four") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 3, 8, 8, 8, 8);
        dude.set_primary_weapon(item::spawn("2x4"));
        const float prob = brute_probability(dude, zed, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.8f, 0.05f);
    }

    SECTION("10/10/10/10, 8 all skills, katana") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 8, 10, 10, 10, 10);
        dude.set_primary_weapon(item::spawn("katana"));
        const float prob = brute_probability(dude, zed, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.975f, 0.025f);
    }
}

TEST_CASE("melee technique prompt suppression guard", "[melee]") {
    clear_all_state();

    CHECK(!melee::is_technique_prompt_suppressed());
    {
        const melee::technique_prompt_suppression_guard suppress_technique_prompt;
        CHECK(melee::is_technique_prompt_suppressed());
    }
    CHECK(!melee::is_technique_prompt_suppressed());
}

TEST_CASE("manual combat mode controls melee action suppression", "[melee]") {
    clear_all_state();

    auto suppressed_during_callback = false;

    g->manual_combat_mode = false;
    avatar_action::handle_melee_action([&suppressed_during_callback]() {
        suppressed_during_callback = melee::is_technique_prompt_suppressed();
    });
    CHECK(suppressed_during_callback);
    CHECK(!melee::is_technique_prompt_suppressed());

    g->manual_combat_mode = true;
    avatar_action::handle_melee_action([&suppressed_during_callback]() {
        suppressed_during_callback = melee::is_technique_prompt_suppressed();
    });
    CHECK(!suppressed_during_callback);
    CHECK(!melee::is_technique_prompt_suppressed());
}

TEST_CASE("manual technique queries include counter techniques", "[melee]") {
    clear_all_state();

    auto target = monster(mtype_id("mon_zombie"));
    auto dude = standard_npc("TestCharacter", dude_pos(), {}, 5, 8, 8, 8, 8);
    const auto style_brawling = matype_id("style_brawling");
    const auto counter = matec_id("tec_brawl_counter_melee");
    const auto defensive = matec_id("tec_brawl_feint_melee");

    dude.martial_arts_data->add_martialart(style_brawling);
    dude.martial_arts_data->set_style(style_brawling);
    dude.set_primary_weapon(item::spawn("2x4"));

    const auto normal_attack_techniques = dude.get_valid_techniques({
        .target = target,
        .weapon = dude.primary_weapon(),
    });
    CHECK(std::ranges::find(normal_attack_techniques, counter) == normal_attack_techniques.end());
    CHECK(std::ranges::find(normal_attack_techniques, defensive) == normal_attack_techniques.end());

    const auto manual_attack_techniques = dude.get_valid_techniques({
        .target = target,
        .weapon = dude.primary_weapon(),
        .use_weighting = false,
        .allow_counter_techniques = true,
        .allow_defensive_techniques = true,
    });
    CHECK(std::ranges::find(manual_attack_techniques, counter) != manual_attack_techniques.end());
    CHECK(std::ranges::find(manual_attack_techniques, defensive) != manual_attack_techniques.end());

    CHECK(dude.pick_technique(target, dude.used_weapon(), false, false, true) == counter);
}

TEST_CASE("manual technique queries require enough moves", "[melee]") {
    clear_all_state();

    auto target = monster(mtype_id("mon_zombie"));
    auto dude = standard_npc("TestCharacter", dude_pos(), {}, 5, 8, 8, 8, 8);
    const auto style_brawling = matype_id("style_brawling");
    const auto defensive = matec_id("tec_brawl_feint_melee");

    dude.martial_arts_data->add_martialart(style_brawling);
    dude.martial_arts_data->set_style(style_brawling);
    dude.set_primary_weapon(item::spawn("2x4"));

    const auto ready_techniques = dude.get_valid_techniques({
        .target = target,
        .weapon = dude.primary_weapon(),
        .use_weighting = false,
        .allow_counter_techniques = true,
        .allow_defensive_techniques = true,
    });
    CHECK(std::ranges::find(ready_techniques, defensive) != ready_techniques.end());

    dude.moves = -dude.get_speed();

    const auto spent_techniques = dude.get_valid_techniques({
        .target = target,
        .weapon = dude.primary_weapon(),
        .use_weighting = false,
        .allow_counter_techniques = true,
        .allow_defensive_techniques = true,
    });
    CHECK(std::ranges::find(spent_techniques, defensive) == spent_techniques.end());
}

TEST_CASE("manual technique prompt includes mutation attacks", "[melee]") {
    clear_all_state();

    const auto fangs = trait_id("FANGS");
    auto target = monster(mtype_id("mon_zombie"));
    auto dude = standard_npc("TestCharacter", dude_pos(), {}, 5, 8, 8, 8, 8);

    dude.set_mutation(fangs);

    const auto mutation_attacks = melee::mutation_attack_prompt_entries(dude, target);
    CHECK(std::ranges::any_of(mutation_attacks, [&fangs](const auto& entry) {
        return entry.name == fangs.obj().name() && entry.available;
    }));
}

/// Checks that a user of a force-unarmed style such as Taekwondo can pick a kick in the manual
/// technique menu with a 2x4 in hand. These users kick with an item in hand, and the automatic
/// pick uses these kicks. The test uses "test_style_kicks" and its "test_tec_kick". It asks for
/// the reason the menu greys out the kick and expects an empty reason. It also expects the kick in
/// the result of the automatic query.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10388
TEST_CASE(
    "offers_kicks_in_the_manual_technique_menu_while_holding_an_item", "[melee][martial_arts]") {
    clear_all_state();
    auto target = monster(mtype_id("mon_zombie"));
    auto dude = standard_npc("TestCharacter", dude_pos(), {}, 5, 8, 8, 8, 8);
    const auto style_kicks = matype_id("test_style_kicks");
    const auto kick = matec_id("test_tec_kick");
    dude.martial_arts_data->add_martialart(style_kicks);
    dude.martial_arts_data->set_style(style_kicks);
    dude.set_primary_weapon(item::spawn("2x4"));
    REQUIRE(dude.is_armed());
    const auto options = Character::technique_query_options{
        .target = target,
        .weapon = dude.primary_weapon(),
        .use_weighting = false,
    };

    CHECK(melee::technique_unavailable_reason(dude, target, options, kick.obj()).empty());
    CHECK(std::ranges::contains(dude.get_valid_techniques(options), kick));
}

TEST_CASE("stunning techniques stun regardless of knockback", "[melee][martial_arts]") {
    clear_all_state();

    const auto effect_stunned = efftype_id("stunned");
    auto& dude = g->u;
    dude.setpos(dude_pos());

    const auto check_stuns = [&dude, &effect_stunned](const matec_id& tec) {
        auto& target =
            spawn_test_monster("mon_zombie", abs_to_bub(dude_pos() + tripoint_rel_ms::east()));
        REQUIRE(tec->stun_dur > 0);
        REQUIRE_FALSE(target.has_effect(effect_stunned));

        auto di = damage_instance();
        auto move_cost = 100;
        dude.perform_technique(tec.obj(), target, di, move_cost);

        CHECK(target.has_effect(effect_stunned));
    };

    SECTION("technique without knockback") {
        const auto tec = matec_id("tec_karate_precise");
        REQUIRE(tec->knockback_dist == 0);
        check_stuns(tec);
    }

    SECTION("technique with powerful knockback") {
        const auto tec = matec_id("tec_crane_precise");
        REQUIRE(tec->knockback_dist > 0);
        REQUIRE(tec->powerful_knockback);
        check_stuns(tec);
    }
}

TEST_CASE("Character attacking a manhack", "[.melee]") {
    monster manhack(mtype_id("mon_manhack"));
    INFO("Manhack has get_dodge() == " + std::to_string(manhack.get_dodge()));

    SECTION("8/8/8/8, no skills, unarmed") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        const float prob = brute_probability(dude, manhack, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.2f, 0.05f);
    }

    SECTION("8/8/8/8, 3 all skills, two-by-four") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 3, 8, 8, 8, 8);
        dude.set_primary_weapon(item::spawn("2x4"));
        const float prob = brute_probability(dude, manhack, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.4f, 0.05f);
    }

    SECTION("10/10/10/10, 8 all skills, katana") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 8, 10, 10, 10, 10);
        dude.set_primary_weapon(item::spawn("katana"));
        const float prob = brute_probability(dude, manhack, num_iters);
        INFO(full_attack_details(dude));
        check_near(prob, 0.7f, 0.05f);
    }
}

TEST_CASE("Zombie attacking a character", "[.melee]") {
    monster zed(mtype_id("mon_zombie"));
    INFO("Zombie has get_hit() == " + std::to_string(zed.get_hit()));

    SECTION("8/8/8/8, no skills, unencumbered") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        const float prob = brute_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        THEN("Character has no significant dodge bonus or penalty") {
            REQUIRE(dude.get_dodge_bonus() < 0.5f);
            REQUIRE(dude.get_dodge_bonus() > -0.5f);
        }

        THEN("Character's dodge skill is roughly equal to zombie's attack skill") {
            REQUIRE(dude.get_dodge() < zed.get_hit() + 0.5f);
            REQUIRE(dude.get_dodge() > zed.get_hit() - 0.5f);
        }

        check_near(prob, 0.5f, 0.05f);
    }

    SECTION("10/10/10/10, 3 all skills, good cotton armor") {
        standard_npc dude(
            "TestCharacter", dude_pos(),
            {"hoodie", "jeans", "long_underpants", "long_undertop", "longshirt"}, 3, 10, 10, 10,
            10);
        const float prob = brute_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.2f, 0.05f);
    }

    SECTION("10/10/10/10, 8 all skills, survivor suit") {
        standard_npc dude("TestCharacter", dude_pos(), {"survivor_suit"}, 8, 10, 10, 10, 10);
        const float prob = brute_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.025f, 0.0125f);
    }
}

TEST_CASE("Manhack attacking a character", "[.melee]") {
    monster manhack(mtype_id("mon_manhack"));
    INFO("Manhack has get_hit() == " + std::to_string(manhack.get_hit()));

    SECTION("8/8/8/8, no skills, unencumbered") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        const float prob = brute_probability(manhack, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        THEN("Character has no significant dodge bonus or penalty") {
            REQUIRE(dude.get_dodge_bonus() < 0.5f);
            REQUIRE(dude.get_dodge_bonus() > -0.5f);
        }

        check_near(prob, 0.9f, 0.05f);
    }

    SECTION("10/10/10/10, 3 all skills, good cotton armor") {
        standard_npc dude(
            "TestCharacter", dude_pos(),
            {"hoodie", "jeans", "long_underpants", "long_undertop", "longshirt"}, 3, 10, 10, 10,
            10);
        const float prob = brute_probability(manhack, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.6f, 0.05f);
    }

    SECTION("10/10/10/10, 8 all skills, survivor suit") {
        standard_npc dude("TestCharacter", dude_pos(), {"survivor_suit"}, 8, 10, 10, 10, 10);
        const float prob = brute_probability(manhack, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.25f, 0.05f);
    }
}

TEST_CASE("Hulk smashing a character", "[.], [melee], [monattack]") {
    monster zed(mtype_id("mon_zombie_hulk"));
    INFO("Hulk has get_hit() == " + std::to_string(zed.get_hit()));

    SECTION("8/8/8/8, no skills, unencumbered") {
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        const float prob = brute_special_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        THEN("Character has no significant dodge bonus or penalty") {
            REQUIRE(dude.get_dodge_bonus() < 0.5f);
            REQUIRE(dude.get_dodge_bonus() > -0.5f);
        }

        check_near(prob, 0.95f, 0.05f);
    }

    SECTION("10/10/10/10, 3 all skills, good cotton armor") {
        standard_npc dude(
            "TestCharacter", dude_pos(),
            {"hoodie", "jeans", "long_underpants", "long_undertop", "longshirt"}, 3, 10, 10, 10,
            10);
        const float prob = brute_special_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.75f, 0.05f);
    }

    SECTION("10/10/10/10, 8 all skills, survivor suit") {
        standard_npc dude("TestCharacter", dude_pos(), {"survivor_suit"}, 8, 10, 10, 10, 10);
        const float prob = brute_special_probability(zed, dude, num_iters);
        INFO("Has get_dodge() == " + std::to_string(dude.get_dodge()));
        check_near(prob, 0.2f, 0.05f);
    }
}

TEST_CASE("Character selects best attack against creature", "[multiattack][melee]") {
    SECTION("Monster with huge bash armor") {
        monster target(mtype_id("mon_test_bash"));
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        dude.set_primary_weapon(item::spawn("test_lucern_hammer"));
        const item& weapon = dude.primary_weapon();
        const attack_statblock& attack = melee::pick_attack(dude, weapon, target);
        REQUIRE(weapon.type->attacks.count("THRUST") == 1);
        CHECK(attack.damage == weapon.type->attacks.at("THRUST").damage);
    }

    SECTION("Monster with huge stab armor") {
        monster target(mtype_id("mon_test_stab"));
        standard_npc dude("TestCharacter", dude_pos(), {}, 0, 8, 8, 8, 8);
        dude.set_primary_weapon(item::spawn("test_lucern_hammer"));
        const item& weapon = dude.primary_weapon();
        const attack_statblock& attack = melee::pick_attack(dude, weapon, target);
        REQUIRE(weapon.type->attacks.count("BASH") == 1);
        CHECK(attack.damage == weapon.type->attacks.at("BASH").damage);
    }
}

/// Checks that a glass pane that shatters on a melee hit is destroyed (#2925).
/// The shatter cuts the arms. A broken arm makes the wielder drop a two-handed weapon.
/// The test sets the right arm to 1 HP and hits until the arm breaks.
/// Then it expects 0 glass panes on the ground and no wielded weapon.
TEST_CASE("destroys a shattered two-handed glass weapon instead of dropping it", "[melee]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& you = get_avatar();
    auto& here = get_map();
    const auto arm_r = bodypart_id("arm_r");
    auto target = monster(mtype_id("mon_zombie"));

    auto arm_broken = false;
    for (auto i = 0; i < 100 && !arm_broken; i++) {
        clear_avatar();
        here.i_clear(you.bub_pos());
        you.set_primary_weapon(item::spawn("test_glass_pane"));
        REQUIRE(you.primary_weapon().is_two_handed(you));
        you.set_part_hp_cur(arm_r, 1);
        damage_instance d;
        you.melee_special_effects(target, d, you.primary_weapon());
        arm_broken = you.get_part_hp_cur(arm_r) == 0;
    }
    REQUIRE(arm_broken);
    CHECK_FALSE(you.is_armed());
    const auto panes = std::ranges::count_if(here.i_at(you.bub_pos()), [](const item* it) {
        return it->typeId() == itype_id("test_glass_pane");
    });
    CHECK(panes == 0);
}
