#include "catch/catch.hpp"
#include "color.h"
#include "game/damage.h"
#include "item.h"
#include "item/melee_attack_text.h"
#include "output.h"
#include "utils/string_utils.h"

#include <string>
#include <vector>

namespace {

auto plain(const std::string& text) -> std::string {
    return remove_color_tags(replace_colors(text));
}

} // namespace

/// Checks that the wield menu shows one value for each attack of a weapon.
/// The menu showed only the first attack and ignored the to-hit bonus of the attacks.
/// The test hammer has a bash attack (50 damage, +1) and a stab attack (45 damage, +0).
TEST_CASE("melee attack text shows each attack", "[item][melee][multiattack]") {
    const auto hammer = item("test_lucern_hammer");

    CHECK(plain(melee_attack_text::damage(hammer, DT_BASH)) == "50/-");
    CHECK(plain(melee_attack_text::damage(hammer, DT_STAB)) == "-/45");
    CHECK(plain(melee_attack_text::damage(hammer, DT_CUT)).empty());
    CHECK(plain(melee_attack_text::to_hit(hammer)) == "+1/0");
}

/// Checks that the to-hit text includes the bonus of the item itself, not only of its attacks.
/// The test adds +2 to the item, so both attacks must show 2 more.
TEST_CASE("melee attack text includes the item to-hit bonus", "[item][melee][multiattack]") {
    auto hammer = item("test_lucern_hammer");
    hammer.set_melee_hit_bonus(2);

    CHECK(plain(melee_attack_text::to_hit(hammer)) == "+3/+2");
}

/// Checks that a weapon with one attack shows one value without a separator.
/// Most weapons are of this type, and their text must not change.
TEST_CASE("melee attack text shows one value for one attack", "[item][melee]") {
    const auto sword = item("test_balanced_sword");

    CHECK(plain(melee_attack_text::damage(sword, DT_CUT))
          == std::to_string(sword.damage_melee(DT_CUT)));
    CHECK(plain(melee_attack_text::damage(sword, DT_STAB)).empty());
}

/// Checks that the second attack has inverse colors in all columns.
/// Without this, it is not clear which values are for the same attack.
/// Damage is yellow. A to-hit bonus is green, a penalty is red, and 0 is gray.
TEST_CASE("melee attack text colors each attack", "[item][melee][multiattack]") {
    auto hammer = item("test_lucern_hammer");
    const auto gray_slash = std::string("<color_light_gray>/</color>");
    const auto gray_dash = std::string("<color_light_gray>-</color>");

    CHECK(melee_attack_text::damage(hammer, DT_BASH)
          == "<color_c_yellow>50</color>" + gray_slash + gray_dash);
    CHECK(melee_attack_text::damage(hammer, DT_STAB)
          == gray_dash + gray_slash + "<color_i_yellow>45</color>");
    CHECK(melee_attack_text::to_hit(hammer)
          == "<color_c_green>+1</color>" + gray_slash + "<color_i_light_gray>0</color>");

    hammer.set_melee_hit_bonus(1);
    CHECK(melee_attack_text::to_hit(hammer)
          == "<color_c_green>+2</color>" + gray_slash + "<color_i_green>+1</color>");

    hammer.set_melee_hit_bonus(-2);
    CHECK(melee_attack_text::to_hit(hammer)
          == "<color_c_red>-1</color>" + gray_slash + "<color_i_red>-2</color>");
}

/// Checks that the text shows two attacks in full and shortens the rest.
/// This keeps the menu columns narrow. No weapon has so many attacks yet, so the test joins texts.
TEST_CASE("melee attack text shortens long lists", "[item][melee][multiattack]") {
    const auto a = melee_attack_text::attack_value{.text = "30", .color = "yellow"};
    const auto b = melee_attack_text::attack_value{.text = "-", .color = "yellow"};

    CHECK(plain(melee_attack_text::join_values({a, b})) == "30/-");
    CHECK(plain(melee_attack_text::join_values({a, b, a})) == "30/-/...");
    CHECK(plain(melee_attack_text::join_values({a, b, a, b})) == "30/-/...");
}
