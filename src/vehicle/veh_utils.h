#pragma once

#include "utils/type_id.h"

class vehicle;
class Character;
class vpart_info;
struct vehicle_part;

namespace veh_utils {
/** Calculates xp for interacting with given part. */
auto calc_xp_gain(const vpart_info& vp, const skill_id& sk, const Character& who) -> int;
/**
 * Returns a part on a given vehicle that a given character can repair.
 * Prefers the most damaged parts that don't need replacements.
 * If no such part exists, returns a null part.
 */
auto most_repairable_part(vehicle& veh, Character& who_arg, bool only_repairable = false)
    -> vehicle_part&;
/**
 * Repairs a given part on a given vehicle by given character.
 * Awards xp and consumes components.
 */
auto repair_part(vehicle& veh, vehicle_part& pt, Character& who) -> bool;
} // namespace veh_utils
