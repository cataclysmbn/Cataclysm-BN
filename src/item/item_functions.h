#pragma once

#include "units/units.h"

class item;
class Character;

namespace item_funcs {

/** Returns whether given item (or one of its gunmods) can be unloaded. */
auto can_be_unloaded(const item& itm) -> bool;

/** Number of shots left, considers if a gun uses ups, ammo, or both */
auto shots_remaining(const Character& who, const item& it) -> int;

} // namespace item_funcs
