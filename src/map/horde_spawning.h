#pragma once
#ifndef CATA_SRC_MAP_HORDE_SPAWNING_H
#    define CATA_SRC_MAP_HORDE_SPAWNING_H

#    include "calendar.h"

#    include <optional>

namespace horde_spawning {

/// Suppresses horde spawning for a while, so that monsters despawned into hordes by a
/// bubble shrink do not reappear at once. Also needed on regrow: a long activity
/// outlasts the suppression started by its shrink.
auto on_bubble_resized() -> void;

auto suppressed() -> bool;

/// A new game or load must clear this: the deadline is a turn of the previous world.
auto set_suppressed_until(const std::optional<time_point>& until) -> void;

} // namespace horde_spawning

#endif // CATA_SRC_MAP_HORDE_SPAWNING_H
