#include "item/melee_attack_text.h"

#include "game/damage.h"
#include "item.h"
#include "itype.h"
#include "utils/string_formatter.h"
#include "utils/string_utils.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <ranges>

namespace {

using melee_attack_text::attack_value;

/// Color name prefixes of the attacks, in the order of the attacks. The first attack has normal
/// colors ("c_"). The second one has inverse colors ("i_"), such as black text on yellow.
/// This shows which values in the different columns are for the same attack.
/// A cell shows one attack for each prefix in this list. No weapon has more than two attacks now.
/// To show more attacks, add a prefix here and update the "shortens long lists" test. The prefix
/// "h_" (blue background) is also available, but the selected menu row has the same background.
/// Each additional attack makes the columns wider, so check the wield menu in a narrow window.
constexpr auto attack_color_prefixes = std::array{"c_", "i_"};

auto with_color(const std::string& text, const std::string& color) -> std::string {
    return string_format("<color_%s>%s</color>", color, text);
}

/// Gets one number for each attack of @p it.
auto attack_values(
    const item& it, const std::function<auto(const attack_statblock&)->int>& get_value)
    -> std::vector<int> {
    return it.type->attacks | std::views::values | std::views::transform(get_value)
         | std::ranges::to<std::vector>();
}

/// Makes the text of a cell. The text is empty if all numbers are 0.
auto format_values(
    const std::vector<int>& values, const std::function<auto(int)->attack_value>& format)
    -> std::string {
    if (std::ranges::all_of(values, [](const int value) { return value == 0; })) { return {}; }
    return melee_attack_text::join_values(
        values | std::views::transform(format) | std::ranges::to<std::vector>());
}

} // namespace

/// See attack_color_prefixes to change how many attacks the text shows before "...".
auto melee_attack_text::join_values(const std::vector<attack_value>& values) -> std::string {
    auto shown = std::vector<std::string>();
    for (auto i = size_t{0}; i < std::min(values.size(), attack_color_prefixes.size()); ++i) {
        const auto& [text, color] = values[i];
        // A missing value has no background, so the values are easier to find.
        shown.push_back(
            text == "-" ? with_color(text, "light_gray")
                        : with_color(text, attack_color_prefixes[i] + color));
    }
    if (values.size() > attack_color_prefixes.size()) {
        shown.push_back(with_color("...", "light_gray"));
    }
    return join(shown, with_color("/", "light_gray"));
}

auto melee_attack_text::damage(const item& it, const damage_type dt) -> std::string {
    const auto values = attack_values(it, [&](const attack_statblock& attack) {
        return it.damage_melee(attack, dt);
    });
    return format_values(values, [](const int value) -> attack_value {
        return {.text = value == 0 ? "-" : std::to_string(value), .color = "yellow"};
    });
}

auto melee_attack_text::to_hit(const item& it) -> std::string {
    const auto values = attack_values(it, [&](const attack_statblock& attack) {
        return attack.to_hit + it.get_melee_hit_bonus();
    });
    return format_values(values, [](const int value) -> attack_value {
        if (value == 0) { return {.text = "0", .color = "light_gray"}; }
        return value > 0 ? attack_value{.text = string_format("+%d", value), .color = "green"}
                         : attack_value{.text = std::to_string(value), .color = "red"};
    });
}
