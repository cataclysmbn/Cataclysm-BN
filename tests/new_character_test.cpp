#include "catch/catch.hpp"
#include "character/avatar.h"
#include "character/mutation.h"
#include "character/pldata.h"
#include "character/profession.h"
#include "character/scenario.h"
#include "game/game.h"
#include "item/item.h"
#include "item/item_contents.h"
#include "item/itype.h"
#include "state_helpers.h"
#include "ui/newcharacter.h"
#include "utils/filesystem.h"
#include "utils/json.h"
#include "utils/path_info.h"
#include "utils/ret_val.h"
#include "utils/string_id.h"
#include "utils/type_id.h"

#include <array>
#include <cstddef>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

auto reset_scenario(avatar& u, const scenario* scen) -> void;

static auto operator<<(std::ostream& s, const std::vector<trait_id>& v) -> std::ostream& {
    for (const auto& e : v) { s << e.c_str() << " "; }
    return s;
}

using starting_item_trait_set = std::vector<trait_id>;
using starting_item_trait_sets_t = std::vector<starting_item_trait_set>;

static auto starting_item_trait_sets(const std::vector<trait_id>& traits)
    -> starting_item_trait_sets_t {
    auto ret = starting_item_trait_sets_t{};
    for (const auto& trait : traits) { ret.push_back({trait}); }
    ret.insert(
        ret.end(),
        {
            {trait_id("ANTIWHEAT"), trait_id("MEATARIAN")},
            {trait_id("ANTIWHEAT"), trait_id("VEGETARIAN")},
            {trait_id("ANTIFRUIT"), trait_id("MEATARIAN")},
            {trait_id("ANTIFRUIT"), trait_id("ANTIJUNK")},
            {trait_id("ANTIWHEAT"), trait_id("ANTIJUNK")},
            {trait_id("LACTOSE"), trait_id("VEGETARIAN")},
            {trait_id("ANTIWHEAT"), trait_id("ANTIJUNK"), trait_id("MEATARIAN")},
        });
    return ret;
}

static auto try_set_traits(Character& ch, const std::vector<trait_id>& traits) -> bool {
    ch.clear_mutations();
    newcharacter::add_traits(ch); // mandatory prof/scen traits
    for (const auto& tr : traits) {
        if (newcharacter::has_conflicting_trait(ch, tr) || !g->scen->traitquery(tr)) {
            return false;
        } else if (!ch.has_trait(tr)) {
            ch.set_mutation(tr);
        }
    }
    return true;
}

static auto get_sanitized_player() -> avatar {
    // You'd think that this hp stuff would be in the c'tor...
    // But the ctor is called by game::game, before we load anatomies
    avatar ret = avatar();
    ret.set_body();
    ret.recalc_hp();

    // Set these to starving/parched so can_eat doesn't return TOO_FULL
    ret.set_stored_kcal(100);
    ret.set_thirst(10000);
    return ret;
}

static auto load_scenario_whitelist(const std::string& scenario_id) -> void {
    const auto json =
        std::string(R"({ "subtype": "whitelist", "scenarios": [ ")") + scenario_id + R"(" ] })";
    auto stream = std::istringstream(json);
    auto jsin = JsonIn(stream);
    auto jo = jsin.get_object();
    scen_blacklist::load_scen_blacklist(jo, "test");
    scenario::check_definitions();
}

struct scoped_scenario_blacklist_reset {
    ~scoped_scenario_blacklist_reset() {
        reset_scenarios_blacklist();
        scenario::check_definitions();
    }
};

struct failure {
    string_id<profession> prof;
    std::vector<trait_id> mut;
    itype_id item_name;
    std::string reason;
};

namespace std {
template <> struct less<failure> {
    auto operator()(const failure& lhs, const failure& rhs) const -> bool {
        return lhs.prof < rhs.prof;
    }
};
} // namespace std

// TODO: According to profiling (interrupt, backtrace, wait a few seconds, repeat) with a sample
// size of 20, 70% of the time is due to the call to Character::set_mutation in try_set_traits.
// When the mutation stuff isn't commented out, the test takes 110 minutes (not a typo)!

TEST_CASE("skin_tone_is_mandatory_with_default", "[new_character][traits]") {
    clear_all_state();

    const auto skin_tone = std::string("skin_tone");
    const auto skin_lighter = trait_id("SKIN_LIGHTER");

    CHECK(mutation_type_exists(skin_tone));
    CHECK(mutation_type_is_mandatory(skin_tone));
    CHECK(mutation_type_swaps_on_conflict(skin_tone));
    CHECK(mutation_type_random_chance(skin_tone) == 0);

    const auto defaults = get_default_mutations_for_types();
    CHECK(std::ranges::any_of(defaults, [&](const auto& default_mutation) {
        return default_mutation.type_id == skin_tone && default_mutation.trait == skin_lighter;
    }));

    auto ch = get_sanitized_player();
    ch.clear_mutations();
    newcharacter::add_default_mutation_type_traits(ch);

    CHECK(ch.has_base_trait(skin_lighter));
    CHECK(ch.has_trait(skin_lighter));
}

// Regression test for #9368: picking a new skin tone removed Albino without refunding its trait
// points, so switching back and forth between Albino and another skin tone gave free points.
TEST_CASE("swapping_skin_tone_refunds_albino_trait_points", "[new_character][traits]") {
    clear_all_state();

    const auto albino = trait_id("ALBINO");
    const auto skin_lighter = trait_id("SKIN_LIGHTER");
    REQUIRE(albino->points < 0);
    REQUIRE(skin_lighter->points == 0);

    auto ch = get_sanitized_player();
    ch.clear_mutations();
    ch.toggle_trait(skin_lighter);

    auto points = points_left();
    const auto start_points = points.trait_points;
    auto num_good = 0;
    auto num_bad = 0;

    // Same steps as picking a trait on the traits tab: swap out the conflicting skin tone, then
    // add the new trait and pay its cost.
    const auto pick = [&](const trait_id& new_trait, const trait_id& expected_old) {
        const auto old_trait = newcharacter::find_swapped_trait(ch, new_trait);
        REQUIRE(old_trait);
        CHECK(*old_trait == expected_old);
        newcharacter::remove_trait_and_refund(ch, *old_trait, points, num_good, num_bad);
        ch.toggle_trait(new_trait);
        points.trait_points -= new_trait->points;
        if (new_trait->points > 0) {
            num_good += new_trait->points;
        } else {
            num_bad += new_trait->points;
        }
    };

    for (auto i = 0; i < 5; i++) {
        pick(albino, skin_lighter);
        CHECK(ch.has_trait(albino));
        CHECK_FALSE(ch.has_trait(skin_lighter));
        CHECK(points.trait_points == start_points - albino->points);
        CHECK(num_bad == albino->points);

        pick(skin_lighter, albino);
        CHECK_FALSE(ch.has_trait(albino));
        CHECK(ch.has_trait(skin_lighter));
        CHECK(points.trait_points == start_points);
        CHECK(num_good == 0);
        CHECK(num_bad == 0);
    }
}

TEST_CASE("default_character_respects_scenario_whitelist", "[new_character][scenario]") {
    const auto whitelisted_scenario = string_id<scenario>("wilderness");
    [[maybe_unused]] const auto reset_blacklist = scoped_scenario_blacklist_reset{};
    load_scenario_whitelist(whitelisted_scenario.c_str());

    auto ch = get_sanitized_player();
    auto points = points_left();
    g->scen = scenario::generic();

    ch.randomize(false, points, true);

    CHECK(g->scen->ident() == whitelisted_scenario);
}

TEST_CASE("scenario_reset_preserves_or_defaults_hair_style", "[new_character][scenario][traits]") {
    clear_all_state();

    const auto* target_scenario = &string_id<scenario>("wilderness").obj();
    const auto default_hair_style = trait_id("hair_medium");
    const auto bald_hair_style = trait_id("HAIR_BALD");

    auto ch = get_sanitized_player();
    ch.male = true;
    ch.prof = profession::generic();
    g->scen = scenario::generic();

    SECTION("uses the default hair style when no hair style is selected") {
        reset_scenario(ch, target_scenario);

        CHECK(ch.has_trait(default_hair_style));
        CHECK(!ch.has_trait(bald_hair_style));
    }

    SECTION("preserves explicitly selected bald hair style") {
        ch.set_mutation(bald_hair_style);

        reset_scenario(ch, target_scenario);

        CHECK(ch.has_trait(bald_hair_style));
        CHECK(!ch.has_trait(default_hair_style));
    }

    g->scen = scenario::generic();
}

/// Checks that a character made from a template starts without the quest progress of its old world.
/// Quest progress is stored in `npctalk_var_*` values on the player (issue #11080).
/// Saves a template with a completed Hub 01 quest var and a `THIEF_MODE` setting, then loads it.
/// Expects the quest var to be gone and `THIEF_MODE` to stay `THIEF_STEAL`.
TEST_CASE("drops_dialogue_vars_when_loading_character_template", "[new_character]") {
    const auto quest_var = std::string{
        "npctalk_var_dialogue_intercom_completed_robofac_intercom_1"};
    const auto template_name = std::string{"test_template_dialogue_vars"};
    auto saved = avatar{};
    saved.set_value(quest_var, "yes");
    saved.set_value("THIEF_MODE", "THIEF_STEAL");
    saved.save_template(template_name, points_left{});

    auto loaded = avatar{};
    auto points = points_left{};
    REQUIRE(loaded.load_template(template_name, points));
    remove_file(PATH_INFO::templatedir() + template_name + ".template");

    CHECK(loaded.get_value(quest_var).empty());
    CHECK(loaded.get_value("THIEF_MODE") == "THIEF_STEAL");
}

TEST_CASE("starting_items", "[slow]") {
    clear_all_state();
    // Every starting trait that interferes with food/clothing
    const std::vector<trait_id> mutations =
        {trait_id("ANTIFRUIT"), trait_id("ANTIJUNK"), trait_id("ANTIWHEAT"),
         // trait_id( "ARM_TENTACLES" ),
         // trait_id( "BEAK" ),
         trait_id("CANNIBAL"),
         // trait_id( "CARNIVORE" ),
         // trait_id( "HERBIVORE" ),
         // trait_id( "HOOVES" ),
         trait_id("LACTOSE"),
         // trait_id( "LEG_TENTACLES" ),
         trait_id("MEATARIAN"),
         // trait_id( "RAP_TALONS" ),
         // trait_id( "TAIL_FLUFFY" ),
         // trait_id( "TAIL_LONG" ),
         trait_id("VEGETARIAN"), trait_id("WOOLALLERGY")};
    // Prof/scen combinations that need to be checked.
    std::unordered_map<const scenario*, std::vector<string_id<profession>>> scen_prof_combos;
    for (const auto& id : scenario::generic()->permitted_professions()) {
        scen_prof_combos[scenario::generic()].push_back(id);
    }

    std::set<failure> failures;

    avatar& ch = get_avatar();

    ch = get_sanitized_player();

    // Avoid false positives from ingredients like salt and cornmeal.
    const avatar control = get_sanitized_player();

    for (const auto& traits : starting_item_trait_sets(mutations)) {
        for (const auto& pair : scen_prof_combos) {
            g->scen = pair.first;
            for (const auto& prof : pair.second) {
                ch.prof = prof;
                if (!try_set_traits(ch, traits)) {
                    continue; // Trait conflict: this prof/scen/trait combo is impossible to attain
                }
                for (const auto male : {true, false}) {
                    ch.worn.clear();
                    ch.reset_encumbrance();
                    ch.male = male;
                    std::vector<detached_ptr<item>> items = prof->items(ch.male, traits);
                    /*
                    for( item * const &it : items ) {
                        const std::vector<item *> it_contents = it->contents.all_items_top();
                        for( item * const &top_content_item : it_contents ) {
                            items.push_back( top_content_item );
                        }
                    }*/

                    for (detached_ptr<item>& det_it : items) {
                        item* it = &*det_it;
                        const bool is_food =
                            !it->is_seed() && it->is_food() && !ch.can_eat(*it).success()
                            && control.can_eat(*it).success();
                        const bool is_armor =
                            it->is_armor() && ch.wear_item(std::move(det_it), false);
                        // Seeds don't count- they're for growing things, not eating
                        if (is_food || is_armor) {
                            failures.insert(
                                failure{prof->ident(), ch.get_mutations(), it->typeId(),
                                        is_food ? "Couldn't eat it" : "Couldn't wear it."});
                        }

                        const bool is_holster = it->is_armor() && it->type->get_use("holster");
                        if (is_holster) {
                            const item& holstered_it = it->get_contained();
                            const bool empty_holster = holstered_it.is_null();
                            if (!empty_holster && !it->can_holster(holstered_it, true)) {
                                failures.insert(
                                    failure{prof->ident(), ch.get_mutations(), it->typeId(),
                                            "Couldn't put item back to holster"});
                            }
                        }
                    }
                } // all genders
            } // all profs
        } // all scens
    }
    std::stringstream failure_messages;
    for (const failure& f : failures) {
        failure_messages << f.prof.c_str() << " " << f.mut << " " << f.item_name.str() << ": "
                         << f.reason << "\n";
    }
    INFO(failure_messages.str());
    REQUIRE(failures.empty());
}
