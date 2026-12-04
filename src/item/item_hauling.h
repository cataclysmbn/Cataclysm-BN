#pragma once

#include "item/item.h"
#include "map/map.h"
#include "math/point.h"

// Checks if items at position are haulable
auto has_haulable_items(const tripoint_bub_ms& pos) -> bool;

// Checks and returns if an item is haulable
// (e.g returns false if checked item has tag Liquid)
auto is_haulable(const item& item) -> bool;
