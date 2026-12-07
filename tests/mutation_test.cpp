#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game/bodypart.h"
#include "item.h"
#include "map/field.h"
#include "map/map.h"
#include "mutation.h"
#include "npc.h"
#include "npctalk.h"
#include "options.h"
#include "player.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "utils/string_id.h"
#include "vehicle/vehicle.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

static const efftype_id effect_accumulated_mutagen("accumulated_mutagen");
static const auto trait_marloss = trait_id("MARLOSS");

auto get_mutations_as_string(const player& p) -> std::string;

// Note: If a category has two mutually-exclusive mutations (like pretty/ugly for Lupine), the
// one they ultimately end up with depends on the order they were loaded from JSON
static void give_all_mutations(
    player& p, const mutation_category_trait& category, const bool include_postthresh) {
    const std::vector<trait_id> category_mutations = mutations_category[category.id];

    // Add the threshold mutations first
    if (include_postthresh && !category.threshold_muts.empty()) {
        for (unsigned int i = 1; i < category.threshold_muts.size(); i++) { // starts at 1 because 0
                                                                            // is NULL for aligning
                                                                            // tier to index
            p.set_mutation(category.threshold_muts[i]);
        }
    }

    for (auto& m : category_mutations) {
        const auto& mdata = m.obj();
        if (include_postthresh || (!mdata.threshold && mdata.threshold_tier == 0)) {
            int mutation_attempts = 10;
            while (mutation_attempts > 0 && p.mutation_ok(m, false, false)) {
                INFO("Current mutations: " << get_mutations_as_string(p));
                INFO("Mutating towards " << m.c_str());
                if (!p.mutate_towards(m)) { --mutation_attempts; }
                CHECK(mutation_attempts > 0);
            }
        }
    }
}

static auto get_total_category_strength(const player& p) -> int {
    int total = 0;
    for (auto& i : p.mutation_category_level) { total += i.second; }

    return total;
}

// Returns the list of mutations a player has as a string, for debugging
auto get_mutations_as_string(const player& p) -> std::string {
    std::ostringstream s;
    for (auto& m : p.get_mutations()) { s << static_cast<std::string>(m) << " "; }
    return s.str();
}

TEST_CASE("Having all mutations give correct highest category", "[mutations]") {
    for (auto& cat : mutation_category_trait::get_all()) {
        const auto& cur_cat = cat.second;
        const auto& cat_id = cur_cat.id;
        if (cat_id == mutation_category_id("ANY") || cat_id == mutation_category_id("MYCUS")) {
            continue;
        }

        GIVEN("The player has all pre-threshold mutations for " + cat_id.str()) {
            npc dummy;
            give_all_mutations(dummy, cur_cat, false);

            THEN(cat_id.str() + " is the strongest category") {
                INFO("MUTATIONS: " << get_mutations_as_string(dummy));
                CHECK(dummy.get_highest_category() == cat_id);
            }
        }

        GIVEN("The player has all mutations for " + cat_id.str()) {
            npc dummy;
            give_all_mutations(dummy, cur_cat, true);

            THEN(cat_id.str() + " is the strongest category") {
                INFO("MUTATIONS: " << get_mutations_as_string(dummy));
                CHECK(dummy.get_highest_category() == cat_id);
            }
        }
    }
}

TEST_CASE(
    "Having all pre-threshold mutations gives a sensible threshold breach chance",
    "[mutation"
    "s]") {
    const float BREACH_CHANCE_MIN = 0.15f;
    const float BREACH_CHANCE_MAX = 0.5f;

    for (auto& cat : mutation_category_trait::get_all()) {
        const auto& cur_cat = cat.second;
        const auto& cat_id = cur_cat.id;
        if (cat_id == mutation_category_id("ANY") || cat_id == mutation_category_id("MYCUS")) {
            continue;
        }

        GIVEN("The player has all pre-threshold mutations for " + cat_id.str()) {
            npc dummy;
            give_all_mutations(dummy, cur_cat, false);

            const int category_strength = dummy.mutation_category_level[cat_id];
            const int total_strength = get_total_category_strength(dummy);
            float breach_chance = category_strength / static_cast<float>(total_strength);

            THEN("Threshold breach chance is at least 0.15") {
                INFO("MUTATIONS: " << get_mutations_as_string(dummy));
                CHECK(breach_chance >= BREACH_CHANCE_MIN);
            }
            THEN("Threshold breach chance is at most 0.4") {
                INFO("MUTATIONS: " << get_mutations_as_string(dummy));
                CHECK(breach_chance <= BREACH_CHANCE_MAX);
            }
        }
    }
}

static auto sum_without_category(
    const std::map<trait_id, float>& chances, const mutation_category_id& cat) -> float {
    float sum = 0.0f;
    for (const auto& c : chances) {
        const auto& mut_categories = c.first->category;
        if (std::find(mut_categories.begin(), mut_categories.end(), cat) == mut_categories.end()) {
            sum += c.second;
        }
    }

    return sum;
}

TEST_CASE(
    "Gaining a mutation in category makes mutations from other categories less likely",
    "[mut"
    "atio"
    "ns"
    "]") {
    for (auto& cat : mutation_category_trait::get_all()) {
        const auto& cur_cat = cat.second;
        const auto& cat_id = cur_cat.id;
        if (cat_id == mutation_category_id("ANY") || cat_id == mutation_category_id("MYCUS")) {
            continue;
        }

        npc zero_mut_dummy;
        std::map<trait_id, float> chances_pre = zero_mut_dummy.mutation_chances();
        float sum_pre = sum_without_category(chances_pre, cat_id);
        for (const mutation_branch& mut : mutation_branch::get_all()) {
            if (zero_mut_dummy.mutation_ok(mut.id, false, false)) { continue; }
            GIVEN("The player gains a mutation " + mut.name()) {
                npc dummy;
                dummy.mutate_towards(mut.id);
                THEN("Sum of chances for mutations not of this category is lower than before") {
                    std::map<trait_id, float> chances_post = dummy.mutation_chances();
                    float sum_post = sum_without_category(chances_post, cat_id);
                    CHECK(sum_post < sum_pre);
                }
            }
        }
    }
}

TEST_CASE(
    "Mutating with full mutagen accumulation results in multiple mutations",
    "[mutations][."
    "]") {
    REQUIRE(get_option<bool>("BALANCED_MUTATIONS"));
    GIVEN("Player with maximum intensity accumulated mutagen") {
        npc dummy;
        dummy.add_effect(effect_accumulated_mutagen, 30_days, bodypart_str_id::NULL_ID());
        AND_GIVEN("The player mutates") {
            dummy.mutate();
            THEN("The player has >3 mutations") { CHECK(dummy.get_mutations().size() > 3); }
        }
    }
}

TEST_CASE("resized rigid armor fits tailed mutants", "[mutations][armor]") {
    auto dummy = npc{};
    // This standalone fixture is not registered in an overmap.
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.set_mutation(trait_id("TAIL_FLUFFY"));

    auto power_armor = item("test_resizable_power_armor");
    CHECK_FALSE(dummy.can_wear(power_armor).success());
    power_armor.set_flag(flag_id("resized_large"));
    CHECK(dummy.can_wear(power_armor).success());

    auto rigid_armor = item("test_resizable_rigid_leg_armor");
    CHECK_FALSE(dummy.can_wear(rigid_armor).success());
    rigid_armor.set_flag(flag_id("resized_large"));
    CHECK(dummy.can_wear(rigid_armor).success());
}

TEST_CASE("Mutating marloss does not crash on missing category data", "[mutations]") {
    npc dummy;

    CHECK(dummy.mutate_towards(trait_marloss));
    CHECK(dummy.has_trait(trait_marloss));
}

/// Block a direct or indirect prerequisite and check that the failed mutation keeps the trait
/// it would cancel. A second path must still work when only the first one is blocked (#8100).
TEST_CASE("skips a prevented prerequisite when mutating towards its child", "[mutations]") {
    const auto [target, reachable] = GENERATE(table<std::string, bool>(
        {{"test_prevents_child", false},
         {"test_prevents_grandchild", false},
         {"test_prevents_alt", true}}));
    CAPTURE(target);
    const auto victim = trait_id("test_prevents_victim");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.set_mutation(trait_id("test_prevents_blocker"));
    if (!reachable) { dummy.set_mutation(victim); }

    CHECK(dummy.mutate_towards(trait_id(target)) == reachable);
    CHECK_FALSE(dummy.has_trait(trait_id("test_prevents_base")));
    CHECK_FALSE(dummy.has_trait(trait_id("test_prevents_child")));
    CHECK(dummy.has_trait(victim));
}

/// Checks that a purge of a mutation gives back the starting trait that it replaced.
/// The character starts with test_innate_skin. test_ench_skin_new has the same type, so a
/// mutation to it removes test_innate_skin. Removal of test_ench_skin_new must give back
/// test_innate_skin, because a starting trait stays with the character.
/// See https://github.com/cataclysmbn/Cataclysm-BN/issues/191
TEST_CASE("restores a starting trait when its replacement is removed", "[mutations]") {
    const auto innate = trait_id("test_innate_skin");
    const auto mutated = trait_id("test_ench_skin_new");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.toggle_trait(innate);
    REQUIRE(dummy.has_base_trait(innate));

    REQUIRE(dummy.mutate_towards(mutated));
    REQUIRE_FALSE(dummy.has_trait(innate));

    dummy.remove_mutation(mutated);
    CHECK_FALSE(dummy.has_trait(mutated));
    CHECK(dummy.has_trait(innate));
}

/// Remove a mutation that cancels two compatible starting traits. Both must return even when
/// only the mutation lists the conflict and neither starting trait has a type (#191).
TEST_CASE("restores starting traits that only their replacement cancels", "[mutations]") {
    const auto bases = {trait_id("test_diet_base"), trait_id("test_shared_base")};
    const auto mutated = trait_id("test_diet_mutation");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    for (const auto& base : bases) { dummy.toggle_trait(base); }

    REQUIRE(dummy.mutate_towards(mutated));
    for (const auto& base : bases) { REQUIRE_FALSE(dummy.has_trait(base)); }

    dummy.remove_mutation(mutated);
    CHECK_FALSE(dummy.has_trait(mutated));
    for (const auto& base : bases) {
        CAPTURE(base);
        CHECK(dummy.has_trait(base));
    }
}

/// Checks that a purge keeps a starting trait off while another mutation still cancels it.
/// test_shared_canceler_a and test_shared_canceler_b both cancel test_shared_base, like
/// BOVINE_BULK and MUT_TOUGH cancel GLASSJAW. The character starts with test_shared_base and
/// mutates to both cancelers. Removal of test_shared_canceler_a must keep test_shared_base off.
/// Removal of test_shared_canceler_b then gives it back.
/// See https://github.com/cataclysmbn/Cataclysm-BN/issues/191
TEST_CASE("keeps a starting trait off while another mutation cancels it", "[mutations]") {
    const auto base = trait_id("test_shared_base");
    const auto canceler_a = trait_id("test_shared_canceler_a");
    const auto canceler_b = trait_id("test_shared_canceler_b");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.toggle_trait(base);

    REQUIRE(dummy.mutate_towards(canceler_a));
    REQUIRE(dummy.mutate_towards(canceler_b));
    REQUIRE_FALSE(dummy.has_trait(base));

    dummy.remove_mutation(canceler_a);
    CHECK_FALSE(dummy.has_trait(canceler_a));
    CHECK_FALSE(dummy.has_trait(base));

    dummy.remove_mutation(canceler_b);
    CHECK_FALSE(dummy.has_trait(canceler_b));
    CHECK(dummy.has_trait(base));
}

/// Checks that two haircuts leave one hairstyle. A starting hairstyle stays a base trait after a
/// haircut. remove_mutation gives back a base trait of the same type, so the second haircut gave
/// back the starting hairstyle and the character had two. test_hair_a, test_hair_b and
/// test_hair_c share one type, like the hairstyles. The character starts with test_hair_a and gets
/// test_hair_b, then test_hair_c, from the barber code. The test expects only test_hair_c.
TEST_CASE("keeps one hairstyle after two haircuts", "[mutations]") {
    const auto hair_a = trait_id("test_hair_a");
    const auto hair_b = trait_id("test_hair_b");
    const auto hair_c = trait_id("test_hair_c");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.toggle_trait(hair_a);
    REQUIRE(dummy.has_base_trait(hair_a));

    talk_function::change_cosmetic_trait(dummy, hair_b);
    talk_function::change_cosmetic_trait(dummy, hair_c);
    CHECK(dummy.has_trait(hair_c));
    CHECK_FALSE(dummy.has_trait(hair_b));
    CHECK_FALSE(dummy.has_trait(hair_a));
}

/// Checks that a purge steps one trait down a line that starts from a starting trait.
/// test_heal_1, test_heal_2 and test_heal_3 copy FASTHEALER, FASTHEALER2 and REGEN. They share one
/// type. The character starts with test_heal_1 and mutates to test_heal_3. Removal of test_heal_3
/// must give back only test_heal_2. Removal of test_heal_2 then gives back test_heal_1.
/// See https://github.com/cataclysmbn/Cataclysm-BN/issues/191
TEST_CASE("steps down one trait when a mutation line starts from a starting trait", "[mutations]") {
    const auto heal_1 = trait_id("test_heal_1");
    const auto heal_2 = trait_id("test_heal_2");
    const auto heal_3 = trait_id("test_heal_3");
    auto dummy = npc{};
    dummy.set_fake(true);
    clear_character(dummy);
    dummy.toggle_trait(heal_1);
    // Each call takes one step along the line.
    for (auto i = 0; i < 2 && !dummy.has_trait(heal_3); i++) { dummy.mutate_towards(heal_3); }
    REQUIRE(dummy.has_trait(heal_3));
    REQUIRE_FALSE(dummy.has_trait(heal_1));

    dummy.remove_mutation(heal_3);
    CHECK(dummy.has_trait(heal_2));
    CHECK_FALSE(dummy.has_trait(heal_1));

    dummy.remove_mutation(heal_2);
    CHECK(dummy.has_trait(heal_1));
    CHECK_FALSE(dummy.has_trait(heal_2));
}

/// Checks that Web Weaver and Web Spinner spin webs in a parked vehicle and not in a moving one.
/// The player sits on a seat of a test golf cart with the trait. Web Weaver is turned on.
/// The test calls suffer() up to 30 times, then applies the field effects of the tile.
/// Web Spinner adds a web on 1 call in 3.
/// With speed 0 and vertical speed 0, a web must appear on that tile.
/// With speed 1000 or vertical speed -1000, no web may appear, because the vehicle leaves the web
/// behind.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/8242
TEST_CASE("web_weaver_spins_webs_in_parked_vehicle", "[mutations][vehicle]") {
    const auto trait = trait_id(GENERATE("WEB_WEAVER", "WEB_SPINNER"));
    const auto [velocity, vertical_velocity, spins] = GENERATE(
        table<int, int, bool>({{0, 0, true}, {1000, 0, false}, {0, -1000, false}}));
    CAPTURE(trait, velocity, vertical_velocity);
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    auto* const veh = here.add_vehicle(vproto_id("golf_cart_4seat_test"), pos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    veh->velocity = velocity;
    veh->vertical_velocity = vertical_velocity;
    you.setpos(pos);
    here.board_vehicle(pos, &you);
    REQUIRE(you.in_vehicle);
    you.set_mutation(trait);
    you.my_mutations[trait].powered = true;

    const auto has_web = [&] {
        const auto* const web = here.get_field(pos, field_type_id("fd_web"));
        return web != nullptr && web->is_field_alive();
    };
    for (auto i = 0; i < 30 && !has_web(); i++) { you.suffer(); }
    // Field effects run every turn too, and must keep the web.
    here.creature_in_field(you);

    CHECK(has_web() == spins);
}
