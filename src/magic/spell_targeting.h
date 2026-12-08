#pragma once

#include "coordinates.h"

class Character;
class spell;

/// Returns whether a selected spell target still satisfies casting-time target checks.
auto spell_target_can_be_resolved(
    const spell& casting, const Character& caster, const tripoint_bub_ms& target) -> bool;

/// Call before you warn the caster that they stand in the spell area.
/// Returns false if the spell cannot target self and its effect is target_attack,
/// projectile_attack, cone_attack or line_attack. The caster is safe from these effects
/// because they apply only to valid targets.
/// Returns true for all other effects. For example, ter_transform, explosion and area_push can
/// change the tile of the caster whatever the valid targets are.
/// Example: a "hostile" target_attack gives false. A "hostile" ter_transform gives true.
auto spell_can_affect_caster(const spell& casting) -> bool;
