#pragma once

#include "coordinates.h"

/// Walking can leave the player one tile beyond any edge of the central submap.
/// Use the same bounds when restoring the saved grid and converting live coordinates.
auto player_fits_bubble_origin(const tripoint_abs_ms& pos, const point_abs_sm& origin) -> bool;
