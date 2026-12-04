#pragma once

#include "math/coordinates.h"

#include <functional>
#include <set>

class Creature;
class spell;

// spells do not reduce in damage the further away from the epicenter the targets are
// rather they do their full damage in the entire area of effect
auto calculate_spell_effect_area(
    const spell& sp, const tripoint_bub_ms& target,
    const std::function<std::set<tripoint_bub_ms>(
        const spell&, const tripoint_bub_ms&, const tripoint_bub_ms&, int, bool)>& aoe_func,
    const Creature& caster, bool ignore_walls = false) -> std::set<tripoint_bub_ms>;
