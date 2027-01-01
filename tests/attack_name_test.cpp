#include "catch/catch.hpp"
#include "item.h"
#include "item/attack_name.h"
#include "itype.h"
#include "output.h"
#include "state_helpers.h"
#include "translations.h"

#include <string>
#include <vector>

namespace {

/// Gets the line above each "Melee damage" line in the item info, without colors.
/// This line shows the name of the attack, or it is the separator "--" if the attack has no name.
auto lines_above_damage(const item& it) -> std::vector<std::string> {
    auto lines = std::vector<std::string>();
    auto previous = std::string();
    for (const auto& entry : it.info()) {
        if (entry.sName.contains("Melee damage")) { lines.push_back(previous); }
        previous = remove_color_tags(entry.sName);
    }
    return lines;
}

} // namespace

/// Checks where the name of an attack comes from: JSON first, then the default for the ID.
/// An unknown ID must show as it is, so that mod authors see that the attack needs a name.
/// The automatic "DEFAULT" attack is not from JSON, so it must have no name.
TEST_CASE("attack name uses json and then the default name", "[item][multiattack]") {
    auto attack = attack_statblock();
    CHECK(attack_name("THRUST", attack) == "Thrust");
    CHECK(attack_name("TEST_UNKNOWN_ATTACK", attack) == "TEST_UNKNOWN_ATTACK");
    CHECK(attack_name("DEFAULT", attack).empty());

    attack.name = no_translation("Half-sword");
    CHECK(attack_name("THRUST", attack) == "Half-sword");
    CHECK(attack_name("TEST_UNKNOWN_ATTACK", attack) == "Half-sword");
}

/// Checks that the item info shows which attack each block of numbers is for.
/// The bash attack of the test hammer has no name in JSON. The stab attack is named there.
/// The second hammer uses "copy-from" and changes the stab damage, so it must keep the name.
TEST_CASE("item info shows the name of each attack", "[item][iteminfo][multiattack]") {
    clear_all_state();
    const auto id = GENERATE(as<std::string>{}, "test_lucern_hammer", "test_lucern_hammer_copy");
    CAPTURE(id);

    const auto expected = std::vector<std::string>{"Attack: Bash", "Attack: Spike thrust"};
    CHECK(lines_above_damage(*item::spawn_temporary(id)) == expected);
}

/// A weapon without "attacks" in JSON has one automatic attack. Its info must not show a name.
TEST_CASE("item info shows no name for the automatic attack", "[item][iteminfo]") {
    clear_all_state();
    const auto expected = std::vector<std::string>{"--"};
    CHECK(lines_above_damage(*item::spawn_temporary("test_balanced_sword")) == expected);
}
