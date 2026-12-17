#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "craft/recipe_dictionary.h"
#include "inventory.h"
#include "item.h"
#include "player_helpers.h"
#include "recipe.h"
#include "state_helpers.h"
#include "type_id.h"

// Test that nested recipes correctly check if child recipes are known
TEST_CASE("nested_recipe_known_check", "[crafting][nested][recipe]") {
    clear_all_state();
    avatar& dummy = get_avatar();
    clear_character(dummy);

    // backpack_hiking has difficulty 4 and autolearn: true
    // This means it requires tailor skill 4 to be "known" via autolearn
    const recipe* hiking_backpack = &recipe_id("backpack_hiking").obj();

    GIVEN("character with no skills") {
        // Ensure character has zero tailor skill
        dummy.set_skill_level(skill_id("tailor"), 0);

        // Get the character's available recipes (recipes they know)
        inventory crafting_inv = dummy.crafting_inventory();
        const recipe_subset& available = dummy.get_available_recipes(crafting_inv);

        THEN("hiking backpack should NOT be in available recipes") {
            CHECK_FALSE(available.contains(*hiking_backpack));
        }
    }

    GIVEN("character with tailor skill 5") {
        // Set tailor skill to 5 (meets difficulty requirement for autolearn)
        dummy.set_skill_level(skill_id("tailor"), 5);

        inventory crafting_inv = dummy.crafting_inventory();
        const recipe_subset& available = dummy.get_available_recipes(crafting_inv);

        THEN("hiking backpack should be in available recipes") {
            CHECK(available.contains(*hiking_backpack));
        }
    }
}

/// Checks a nested category that a mod or an update adds to an existing save.
/// forget_all_recipes removes test_nested_sandwiches from the learned recipes, like that save.
/// The character must know test_nested_sandwiches, or the crafting menu hides it.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/9901
TEST_CASE("old_characters_know_new_nested_categories", "[crafting][nested][recipe]") {
    clear_all_state();
    auto& you = get_avatar();
    clear_character(you);
    you.forget_all_recipes();

    CHECK(you.knows_recipe(&recipe_id("test_nested_sandwiches").obj()));
}

/// Checks nested categories that must not autolearn: one with "autolearn": false, a copy of
/// it, and one with "never_learn": true. The character must not know any of them.
TEST_CASE("nested_categories_without_autolearn_stay_unknown", "[crafting][nested][recipe]") {
    clear_all_state();
    auto& you = get_avatar();
    clear_character(you);
    you.forget_all_recipes();

    for (const auto* id :
         {"test_nested_sandwiches_manual", "test_nested_sandwiches_manual_copy",
          "test_nested_sandwiches_npc"}) {
        CAPTURE(id);
        CHECK_FALSE(you.knows_recipe(&recipe_id(id).obj()));
    }
}
