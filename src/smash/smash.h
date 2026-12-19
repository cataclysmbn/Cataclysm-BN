#pragma once

#include "coordinates.h"

#include <string>

class avatar;
class Character;
class map;

namespace smash {

/// What one smash hit did.
struct hit_result {
    /// Something was hit.
    bool did_bash = false;
    /// The hit destroyed what it hit.
    bool destroyed = false;
    /// Smashing must not go on: the weapon shattered or the floor under the avatar collapsed.
    bool stop = false;
};

/// Strength that @p you smash with: strength plus the bash damage of the weapon or the mount.
auto smash_strength(const avatar& you) -> int;

/// Hit the furniture, terrain or vehicle at @p target once, as the `smash` action does.
/// Applies the move cost, stamina cost, weapon wear and glass weapon shattering.
/// @param smash_floor hit the floor at @p target instead of what stands on it
auto hit(avatar& you, const tripoint_bub_ms& target, bool smash_floor) -> hit_result;

/// True when a hit with @p strength can destroy the furniture or terrain at @p target.
/// With less strength than the lowest roll, more hits never destroy it.
auto can_destroy(const map& m, const tripoint_bub_ms& target, int strength) -> bool;

/// True when the player should be asked whether to keep smashing @p target after @p result.
/// False when the `SMASH_UNTIL_DESTROYED` option is off, the hit destroyed or missed the target,
/// smashing must stop, the target is a floor or a vehicle, or more hits cannot destroy it.
auto should_offer_repeat(
    const map& m, const tripoint_bub_ms& target, bool smash_floor, const hit_result& result,
    int strength) -> bool;

/// Name of the furniture or terrain that a smash at @p target hits.
auto target_name(map& m, const tripoint_bub_ms& target) -> std::string;

/// True when @p who has too little stamina to keep smashing without a rest.
auto is_low_stamina(const Character& who) -> bool;

/// True when @p you can smash this turn. Prints why not when a mech mount has no power.
auto mount_can_smash(const avatar& you) -> bool;

} // namespace smash
