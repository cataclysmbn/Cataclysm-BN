#pragma once
#ifndef CATA_SRC_MAP_HORDE_SPAWNING_H
#    define CATA_SRC_MAP_HORDE_SPAWNING_H

#    include "calendar.h"

#    include <optional>

namespace horde_spawning {

/// Called when the reality bubble shrinks or regrows. Monsters despawned by a
/// shrink become horde population on the overmap. While suppression is active,
/// horde populations do not funnel-spawn into the bubble, so they do not
/// immediately re-materialize at the new bubble edge. A regrow restarts the
/// timer: a long activity outlasts the suppression started by its shrink.
auto on_bubble_resized() -> void;

/// Whether horde funnel spawning is currently suppressed.
auto suppressed() -> bool;

/// Overrides the suppression deadline. A nullopt clears it, which a new game or
/// load must do: the deadline is a turn of the world that set it.
auto set_suppressed_until(const std::optional<time_point>& until) -> void;

} // namespace horde_spawning

#endif // CATA_SRC_MAP_HORDE_SPAWNING_H
