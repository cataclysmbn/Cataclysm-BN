#include "avatar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "json.h"
#include "magic/magic.h"
#include "magic/magic_spell_effect_helpers.h"
#include "magic/spell_targeting.h"
#include "map_helpers.h"
#include "npc.h"
#include "player_helpers.h"
#include "state_helpers.h"

#include <sstream>

TEST_CASE("line_attack", "[magic]") {
    clear_all_state();
    // manually construct a testable spell
    std::istringstream str(
        "  {\n"
        "    \"id\": \"test_line_spell\",\n"
        "    \"name\": { \"str\": \"Test Line Spell\" },\n"
        "    \"description\": \"Spews a line of magic\",\n"
        "    \"valid_targets\": [ \"ground\" ],\n"
        "    \"damage_type\": \"true\",\n"
        "    \"min_range\": 5,\n"
        "    \"max_range\": 5,\n"
        "    \"effect\": \"line_attack\",\n"
        "    \"min_aoe\": 0,\n"
        "    \"max_aoe\": 0,\n"
        "    \"flags\": [ \"VERBAL\", \"NO_HANDS\", \"NO_LEGS\" ]\n"
        "  }\n");

    JsonIn in(str);
    JsonObject obj(in);
    spell_type::load_spell(obj, "");

    spell sp(spell_id("test_line_spell"));

    // set up Character to test with, only need position
    g->u.setpos(test_origin);
    npc& c = spawn_npc(bub_test_origin(), "test_talker");
    clear_character(c);
    c.setpos(test_origin);

    // target point 5 tiles east of zero
    const auto target = abs_to_bub(test_origin + tripoint_rel_ms(5, 0, 0));

    // Ensure that AOE=0 spell covers the 5 tiles along vector towards target
    SECTION("aoe=0") {
        const std::set<tripoint_bub_ms> reference(
            {abs_to_bub(test_origin + tripoint_rel_ms(1, 0, 0)),
             abs_to_bub(test_origin + tripoint_rel_ms(2, 0, 0)),
             abs_to_bub(test_origin + tripoint_rel_ms(3, 0, 0)),
             abs_to_bub(test_origin + tripoint_rel_ms(4, 0, 0)),
             abs_to_bub(test_origin + tripoint_rel_ms(5, 0, 0))});

        std::set<tripoint_bub_ms> targets =
            calculate_spell_effect_area(sp, target, spell_effect::spell_effect_line, c, true);

        CHECK(reference == targets);
    }
}

/// Checks when spell targeting shows "WARNING!  IN RANGE" for the caster.
/// The caster stands at 0,0,0 and aims at 2,0,0. Each spell has an area of radius 4.
/// "test_hostile_bolt_spell" is a projectile_attack that hits only hostile creatures.
/// It cannot affect the caster, so it must not warn.
/// "test_self_blast_spell" is a target_attack that can hit self, so it must warn.
/// "test_spell_lava" is a ter_transform that targets only hostile creatures.
/// A cast turns the floor under the caster into lava, so it must warn.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/2666
TEST_CASE("warns_caster_only_about_spells_that_can_affect_the_caster", "[magic][aoe]") {
    clear_all_state();
    for (const auto* const json : {
             R"({ "id": "test_hostile_bolt_spell", "name": { "str": "Test Hostile Bolt" },
                  "description": "Hits hostile creatures around the target.",
                  "valid_targets": [ "hostile" ], "effect": "projectile_attack",
                  "min_range": 5, "max_range": 5, "min_aoe": 4, "max_aoe": 4 })",
             R"({ "id": "test_self_blast_spell", "name": { "str": "Test Self Blast" },
                  "description": "Hits everything around the target.",
                  "valid_targets": [ "self", "hostile" ], "effect": "target_attack",
                  "min_range": 5, "max_range": 5, "min_aoe": 4, "max_aoe": 4 })"}) {
        auto str = std::istringstream(json);
        auto in = JsonIn(str);
        auto obj = JsonObject(in);
        spell_type::load_spell(obj, "");
    }

    const auto warns = [](const char* id) {
        const auto sp = spell(spell_id(id));
        return sp.in_aoe(tripoint_bub_ms::zero(), tripoint_bub_ms(2, 0, 0))
            && spell_can_affect_caster(sp);
    };
    CHECK_FALSE(warns("test_hostile_bolt_spell"));
    CHECK(warns("test_self_blast_spell"));
    CHECK(warns("test_spell_lava"));
}
