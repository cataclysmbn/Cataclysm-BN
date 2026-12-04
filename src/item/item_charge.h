#pragma once

#include "utils/type_id.h"

class item;

/// Returns the item that holds the charges of `it`: the magazine loaded in `it`, such as the
/// battery in a flashlight, or `it` itself if no magazine is loaded. Use it when you change charges
/// with your own rule, for example a relic recharge that can also drain. Some tool types accept no
/// ammo, for example a tool that a mod defines as a transform target. `item::ammo_set` with battery
/// ammo fails on such a tool, but works on its battery. To add charges from a power source, call
/// `add_charges` instead.
auto charge_target(item& it) -> item&;

/// How many charges `add_charges` adds, and which ammo it loads.
struct add_charges_options {
    /// Maximum number of charges to add, for example the charges that a UPS can supply this turn.
    int qty = 0;
    /// Ammo to load into a target that holds no ammo, usually `itype_battery`.
    itype_id fallback;
};

/// Charges a tool from a power source: a UPS, a recharge station on a grid or in a vehicle, or a
/// hand crank. Call it instead of `item::ammo_set` to put the charges into the battery of the tool
/// and to stay at or below its capacity.
/// Adds `opts.qty` charges to the target that `charge_target` returns, but not more than its free
/// capacity. If the target holds no ammo and accepts ammo, loads `opts.fallback`. If the target
/// accepts no ammo, adds plain charges. Otherwise keeps the current ammo.
/// Returns the number of charges added. Take that number from the power source.
/// Returns 0 and changes nothing if the target is full, has no capacity (a flashlight without a
/// battery), or `opts.qty` is 0 or less. If the target does not accept `opts.fallback`, shows a
/// debug message and returns 0.
/// Example: a flashlight holds a light battery with 90 of 100 charges.
/// `add_charges( flashlight, { .qty = 25, .fallback = itype_battery } )` sets the battery to 100
/// charges and returns 10.
auto add_charges(item& it, const add_charges_options& opts) -> int;
