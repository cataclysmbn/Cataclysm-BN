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

/// The wield menu must show each attack of a weapon, not only the default one.
TEST_CASE("melee attack text shows each attack", "[item][melee][multiattack]") {
    auto hammer = item("test_lucern_hammer");

    CHECK(plain(melee_attack_text::damage(hammer, DT_BASH)) == "50/-");
    CHECK(plain(melee_attack_text::damage(hammer, DT_STAB)) == "-/45");
    CHECK(plain(melee_attack_text::damage(hammer, DT_CUT)).empty());
    CHECK(plain(melee_attack_text::to_hit(hammer)) == "+1/0");

    hammer.set_melee_hit_bonus(2);
    CHECK(plain(melee_attack_text::to_hit(hammer)) == "+3/+2");
}

/// A weapon with one attack must show one value without a separator.
TEST_CASE("melee attack text shows one value for one attack", "[item][melee]") {
    const auto sword = item("test_balanced_sword");

    CHECK(plain(melee_attack_text::damage(sword, DT_CUT))
          == std::to_string(sword.damage_melee(DT_CUT)));
    CHECK(plain(melee_attack_text::damage(sword, DT_STAB)).empty());
}

/// The second attack has inverse colors, so its values are easy to match between columns.
TEST_CASE("melee attack text colors each attack", "[item][melee][multiattack]") {
    auto hammer = item("test_lucern_hammer");
    const auto gray_slash = std::string("<color_light_gray>/</color>");

    CHECK(melee_attack_text::damage(hammer, DT_STAB)
          == "<color_light_gray>-</color>" + gray_slash + "<color_i_yellow>45</color>");

    hammer.set_melee_hit_bonus(-2);
    CHECK(melee_attack_text::to_hit(hammer)
          == "<color_c_red>-1</color>" + gray_slash + "<color_i_red>-2</color>");
}

/// No weapon has three attacks yet, so this test joins the texts directly.
TEST_CASE("melee attack text shortens long lists", "[item][melee][multiattack]") {
    const auto a = melee_attack_text::attack_value{.text = "30", .color = "yellow"};
    const auto b = melee_attack_text::attack_value{.text = "-", .color = "yellow"};

    CHECK(plain(melee_attack_text::join_values({a, b, a})) == "30/-/...");
}
