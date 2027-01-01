#pragma once

#include <string>
#include <vector>

class item;
enum damage_type : int;

/// Short texts that show the melee stats of an item in a table cell, such as the wield menu.
///
/// An item with one attack gives one value. An item with more attacks gives one value for each
/// attack, such as "34/-". The order is the same in all texts and in the item info.
/// The second attack has inverse colors in all texts.
namespace melee_attack_text {

/// Text for one attack. The color is a color name without a prefix, such as "yellow".
struct attack_value {
    std::string text;
    std::string color;
};

/// Joins and colors one text for each attack. Attacks after the second one become "...".
auto join_values(const std::vector<attack_value>& values) -> std::string;

/// Damage of type @p dt for each attack. Empty if no attack deals this type of damage.
auto damage(const item& it, damage_type dt) -> std::string;

/// To-hit bonus for each attack. Empty if no attack has a bonus or a penalty.
auto to_hit(const item& it) -> std::string;

} // namespace melee_attack_text
