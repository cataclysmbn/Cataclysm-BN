#include "magic/spell_targeting.h"

#include "character.h"
#include "creature.h"
#include "game.h"
#include "magic/magic.h"

#include <algorithm>
#include <array>

namespace {

auto spell_target_is_visible(
    const spell& casting, const Character& caster, const tripoint_bub_ms& target) -> bool {
    if (casting.is_valid_target(target_ground) || caster.sees(target)) { return true; }

    const auto* const target_critter = g->critter_at<Creature>(target, true);
    return target_critter != nullptr
        && (caster.sees(*target_critter) || caster.sees_with_infrared(*target_critter)
            || caster.sees_with_specials(*target_critter));
}

} // namespace

auto spell_target_can_be_resolved(
    const spell& casting, const Character& caster, const tripoint_bub_ms& target) -> bool {
    return casting.is_valid_target(caster, target)
        && spell_target_is_visible(casting, caster, target);
}

auto spell_can_affect_caster(const spell& casting) -> bool {
    static constexpr auto filtered_effects =
        std::array{"target_attack", "projectile_attack", "cone_attack", "line_attack"};
    return casting.is_valid_target(target_self)
        || !std::ranges::contains(filtered_effects, casting.effect());
}
