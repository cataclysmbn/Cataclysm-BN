#pragma once

#include "sol/forward.hpp"

struct sound_event;

namespace cata::detail {

/// Returns the lowest volume in dB that a monster with normal hearing notices from `tiles` tiles
/// away over open ground, when the background noise is `ambient` mdB. `tiles` must be 0 or more.
/// 0 is the tile of the sound itself.
/// The distance is north, south, east or west. The game measures sound distance as dx + dy, so the
/// range on a diagonal is about half.
auto open_field_volume_for_range(double tiles, short ambient) -> short;

/// Reads the table of `gapi.make_sound`. Raises a Lua error that names the key with a wrong value.
auto sound_event_from_lua(const sol::table& opts) -> sound_event;

} // namespace cata::detail
