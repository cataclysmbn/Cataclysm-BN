#pragma once

#include "coordinates.h"
#include "type_id.h"

#include <string>

class item;
class player;

/// Plant examine helpers shared by the built-in examine actions and the Lua bindings.
namespace plant_examine {

/// What picking a wild plant gives and leaves behind.
struct pick_plant_options {
    /// Item given, more of it with higher survival skill.
    itype_id item_type;
    /// Terrain the plant turns into once picked.
    ter_id new_ter;
    /// Also give the `seed_` item of `item_type`.
    bool seeds = false;
};

/// Picks a wild plant: asks first unless auto-foraging, gives `opts.item_type` by survival
/// skill (and its `seed_` item when `opts.seeds` is true), then turns the plant into
/// `opts.new_ter`.
auto pick_plant(player& p, const tripoint_bub_ms& examp, const pick_plant_options& opts) -> void;

/// True if `p` can drink `nectar` from a flower: an active proboscis or hummingbird beak,
/// room for its calories, and nothing worn over the mouth.
auto can_drink_nectar(const player& p, const item& nectar) -> bool;

/// Gives `p` one `itemid` from a harvest (dropped if it doesn't fit or `force_drop` is set).
/// Foraged items may be secretly poisonous or hallucinogenic.
auto handle_harvest(player& p, const std::string& itemid, bool force_drop) -> void;

} // namespace plant_examine
