#pragma once

#include "coordinates.h"
#include "type_id.h"

#include <string>

class item;
class player;

/// Plant examine helpers shared by the built-in examine actions and the Lua bindings.
namespace plant_examine {

/// Picks a wild plant: asks first unless auto-foraging, gives `item_type` by survival skill
/// (and its `seed_` item when `seeds` is true), then turns the plant into `new_ter`.
auto pick_plant(
    player& p, const tripoint_bub_ms& examp, const itype_id& item_type, const ter_id& new_ter,
    bool seeds = false) -> void;

/// True if `p` can drink `nectar` from a flower: an active proboscis or hummingbird beak,
/// room for its calories, and nothing worn over the mouth.
auto can_drink_nectar(const player& p, const item& nectar) -> bool;

/// Gives `p` one `itemid` from a harvest (dropped if it doesn't fit or `force_drop` is set).
/// Foraged items may be secretly poisonous or hallucinogenic.
auto handle_harvest(player& p, const std::string& itemid, bool force_drop) -> void;

} // namespace plant_examine
