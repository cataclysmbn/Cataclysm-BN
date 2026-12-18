#pragma once

#include "coordinates.h"

class map;
struct map_bash_info;

/// Strength range that a bash rolls against: a hit with strength at or above `min` can succeed.
struct bash_strength_range {
    int min = -1;
    int max = -1;
};

/// Bash data of the furniture or terrain that a normal bash (not `destroy`) at @p p hits.
/// Returns nullptr when nothing there can be bashed that way.
/// Floor terrain counts only when @p bash_floor is true.
auto bash_target_info(const map& m, const tripoint_bub_ms& p, bool bash_floor)
    -> const map_bash_info*;

/// Strength range of @p bash at @p p after the `_blocked` and `_supported` overrides.
/// A `BLOCKSDOOR` furniture next to @p p applies `_blocked`; a roof support below applies
/// `_supported`.
auto effective_bash_range(const map& m, const tripoint_bub_ms& p, const map_bash_info& bash)
    -> bash_strength_range;
