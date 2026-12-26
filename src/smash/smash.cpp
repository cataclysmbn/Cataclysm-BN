#include "smash/smash.h"

#include "action.h"
#include "avatar.h"
#include "game.h"
#include "game/bodypart.h"
#include "game/damage.h"
#include "item.h"
#include "map/map.h"
#include "map/map_bash.h"
#include "map/mapdata.h"
#include "messages.h"
#include "monster.h"
#include "mtype.h"
#include "options.h"
#include "output.h"
#include "rng.h"
#include "sounds.h"
#include "translations.h"
#include "type_id.h"
#include "units_mass.h"
#include "vehicle/vpart_position.h"

#include <optional>

namespace {

const skill_id skill_melee("melee");

/// Weapon wear, stamina cost, practice and glass shattering after a hit on foot.
/// Returns true when the weapon shattered.
auto apply_unmounted_hit_costs(avatar& you) -> bool {
    auto& weapon = you.primary_weapon();
    you.handle_melee_wear(weapon);
    const auto mod_sta = static_cast<int>(
        ((weapon.weight() / 10_gram) + 200
         + static_cast<int>(get_option<float>("PLAYER_BASE_STAMINA_REGEN_RATE")))
        * -1);
    you.mod_stamina(mod_sta);
    if (you.get_skill_level(skill_melee) == 0) { you.practice(skill_melee, rng(0, 1) * rng(0, 1)); }
    const auto vol = static_cast<int>(weapon.volume() / units::legacy_volume_factor);
    if (!weapon.can_shatter() || rng(0, vol + 3) >= vol) { return false; }

    add_msg(m_bad, _("Your %s shatters!"), weapon.tname());
    weapon.spill_contents(you.bub_pos());
    // Destroy it before the cuts, which can make the player drop it.
    you.remove_primary_weapon();
    sound_event se;
    se.origin = you.bub_pos();
    se.volume = 70;
    se.category = sounds::sound_t::combat;
    se.description = _("CRACK!");
    se.id = "smash";
    se.variant = "glass";

    sounds::sound(se);
    you.deal_damage(nullptr, bodypart_id("hand_r"), damage_instance(DT_CUT, rng(0, vol)));
    if (vol > 20) {
        // Hurt left arm too, if it was big
        you.deal_damage(nullptr, bodypart_id("hand_l"),
                        damage_instance(DT_CUT, rng(0, static_cast<int>(vol * .5))));
    }
    you.check_dead_state();
    return true;
}

/// Ask where to go when the floor under @p you is gone, or let @p you fall.
auto escape_collapsed_floor(avatar& you) -> void {
    auto& here = get_map();
    std::optional<tripoint_rel_ms> to_safety;
    while (true) {
        to_safety = choose_direction(_("Floor below destroyed!  Move where?"));
        if (to_safety && *to_safety == tripoint_rel_ms::zero()) { to_safety.reset(); }
        if (!to_safety && query_yn(_("Fall down?"))) { break; }

        if (to_safety) {
            const auto oldpos = you.bub_pos();
            const auto newpos = you.bub_pos() + *to_safety;
            // game::walk_move will return true even if you don't move
            if (g->walk_move(newpos) && you.bub_pos() != oldpos) { break; }
        }
    }
    if (!to_safety) {
        // HACK! We should have a "fall down" function instead of invoking ledge trap
        here.creature_on_trap(you, false);
    }
}

} // namespace

namespace smash {

auto smash_strength(const avatar& you) -> int {
    ///\EFFECT_STR increases smashing capability
    if (you.is_mounted()) {
        const auto* mon = you.mounted_creature.get();
        return you.str_cur + mon->mech_str_addition()
             + mon->type->melee_dice * mon->type->melee_sides;
    }
    return you.str_cur + you.primary_weapon().damage_melee(DT_BASH);
}

auto hit(avatar& you, const tripoint_bub_ms& target, const bool smash_floor) -> hit_result {
    auto& here = get_map();
    const auto& weapon = you.primary_weapon();
    const auto move_cost = static_cast<int>(!you.is_armed() ? 80 : you.attack_cost(weapon) * 0.8);
    const auto smashskill = smash_strength(you);
    const auto mech_smash = you.is_mounted();

    const auto bash = bash_params{
        .strength = smashskill,
        .silent = false,
        .destroy = false,
        .bash_floor = smash_floor,
        .roll = static_cast<float>(rng_float(0, 1.0f)),
        .bashing_from_above = false,
        .do_recurse = true,
        .caused_by_player = true};
    const auto bashed = here.bash(target, bash);
    if (!bashed.did_bash) {
        add_msg(_("There's nothing there to smash!"));
        return {};
    }

    auto result = hit_result{.did_bash = true, .destroyed = bashed.success, .stop = false};
    if (!mech_smash) { result.stop = apply_unmounted_hit_costs(you); }
    you.moves -= move_cost;

    if (smashskill < here.bash_resistance(target) && one_in(10)) {
        if (here.has_furn(target) && here.furn(target).obj().bash.str_min != -1) {
            // %s is the smashed furniture
            add_msg(m_neutral, _("You don't seem to be damaging the %s."), here.furnname(target));
        } else {
            // %s is the smashed terrain
            add_msg(m_neutral, _("You don't seem to be damaging the %s."), here.tername(target));
        }
    }

    if (!here.has_floor_or_support(you.bub_pos())
        && !here.has_flag_ter("GOES_DOWN", you.bub_pos())) {
        escape_collapsed_floor(you);
        result.stop = true;
    }
    return result;
}

auto can_destroy(const map& m, const tripoint_bub_ms& target, const int strength) -> bool {
    const auto* bash = bash_target_info(m, target, false);
    return bash != nullptr && strength >= effective_bash_range(m, target, *bash).min;
}

auto should_offer_repeat(
    const map& m, const tripoint_bub_ms& target, const bool smash_floor, const hit_result& result,
    const int strength) -> bool {
    return get_option<bool>("SMASH_UNTIL_DESTROYED") && result.did_bash && !result.destroyed
        && !result.stop && !smash_floor && !m.veh_at(target) && can_destroy(m, target, strength);
}

auto target_name(map& m, const tripoint_bub_ms& target) -> std::string {
    if (m.has_furn(target) && m.furn(target).obj().bash.str_max != -1) {
        return m.furnname(target);
    }
    return m.tername(target);
}

auto is_low_stamina(const Character& who) -> bool {
    return who.get_stamina() < who.get_stamina_max() / 3;
}

auto mount_can_smash(const avatar& you) -> bool {
    if (!you.is_mounted()) { return true; }
    const auto* mons = you.mounted_creature.get();
    if (!mons->has_flag(MF_RIDEABLE_MECH) || mons->check_mech_powered()) { return true; }
    add_msg(m_bad, _("Your %s refuses to move as its batteries have been drained."),
            mons->get_name());
    return false;
}

} // namespace smash
