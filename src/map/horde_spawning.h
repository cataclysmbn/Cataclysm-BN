#pragma once
#ifndef CATA_SRC_MAP_HORDE_SPAWNING_H
#    define CATA_SRC_MAP_HORDE_SPAWNING_H

#    include "calendar.h"

#    include <optional>

namespace horde_spawning {

/// Called when the reality bubble shrinks and its edge monsters are despawned
/// into the overmap. While suppression is active, horde populations do not
/// funnel-spawn into the bubble, so a bubble that regrows after a shrink does
/// not immediately re-materialize those zombies right at the new bubble edge.
auto on_bubble_shrank() -> void;

/// Whether horde funnel spawning is currently suppressed.
auto suppressed() -> bool;

/// Overrides the suppression deadline; used by tests. A nullopt clears it.
auto set_suppressed_until(const std::optional<time_point>& until) -> void;

} // namespace horde_spawning

#endif // CATA_SRC_MAP_HORDE_SPAWNING_H
