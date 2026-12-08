#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

/// Creature value that names the tile to draw in place of the creature's own sprite.
/// It is a normal creature value, so it is saved with the creature.
inline const auto sprite_override_key = std::string("sprite_override");

/// Removes a season suffix, as in `mon_hare_season_winter`. A tile lookup takes the name without
/// the suffix and picks the variant for the current season itself.
inline auto without_season_suffix(std::string_view tile_id) -> std::string {
    constexpr auto suffixes = std::array<
        std::string_view,
        4>{"_season_spring", "_season_summer", "_season_autumn", "_season_winter"};
    const auto found = std::ranges::find_if(suffixes, [&](const auto suffix) {
        return tile_id.ends_with(suffix);
    });
    if (found != suffixes.end()) { tile_id.remove_suffix(found->size()); }
    return std::string(tile_id);
}
