#pragma once

#include "coordinates.h"
#include "utils/detached_ptr.h"

class item;

/// Item counts from `put_in_cargo_or_ground` for cargo and ground.
/// For an item counted by charges, the counts are charges.
struct cargo_or_ground_result {
    int in_cargo = 0;
    int on_ground = 0;
};

/// Put an item at `pos` for a character: a drop, a craft result, or an unwielded item.
/// Use the working vehicle cargo part at `pos` first.
/// If `pos` is a vehicle tile with no floor below, use cargo parts of that vehicle on adjacent
/// tiles next.
/// Put the rest on the ground at `pos`.
/// Example: for 400 rocks (100 L) on a vehicle tile with 75 L of free cargo space, the result is
/// `{ .in_cargo = 300, .on_ground = 100 }`.
auto put_in_cargo_or_ground(const tripoint_bub_ms& pos, detached_ptr<item>&& it)
    -> cargo_or_ground_result;
