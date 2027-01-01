#pragma once

/// Background noise in mdB SPL, which sounds must compete with. Rain and wind raise it above
/// ground.
struct ambient_volumes {
    short underground;
    short indoors;
    short outdoors;

    /// Returns the background noise on a tile. `is_indoors` has no effect below ground.
    auto at(int zlev, bool is_indoors) const -> short;
};

/// Returns the background noise for the current weather and wind.
auto get_ambient_volumes() -> ambient_volumes;
