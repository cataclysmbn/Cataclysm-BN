#include "avatar.h"
#include "avatar_action.h"
#include "coordinates.h"
#include "creature.h"
#include "debug.h"
#include "dispersion.h"
#include "enums.h"
#include "faction.h"
#include "game.h"
#include "game/creature_functions.h"
#include "game_constants.h"
#include "gun_mode.h"
#include "item.h"
#include "item/ammo_effect.h"
#include "itype.h"
#include "map/field_type.h"
#include "map/map.h"
#include "messages.h"
#include "npc.h"
#include "player.h"
#include "projectile.h"
#include "ranged.h"
#include "translations.h"
#include "ui.h"
#include "utils/string_formatter.h"
#include "value_ptr.h"
#include "veh_type.h"
#include "vehicle.h"
#include "vehicle_functions.h"
#include "vehicle_part.h"
#include "vehicle_selector.h"
#include "vpart_position.h"
#include "vpart_range.h"

#include <algorithm>
#include <memory>

static const itype_id fuel_type_battery("battery");

static const efftype_id effect_on_roof("on_roof");

static const trait_id trait_LASER_GUIDED("LASER_GUIDED");

namespace {

const skill_id skill_computer("computer");
const skill_id skill_electronics("electronics");
const skill_id skill_gun("gun");

constexpr auto baseline_marksmanship = 5;
constexpr auto baseline_auto_range = 20;

auto turret_operator_skill(const vehicle& veh) -> int {
    const auto& you = get_avatar();
    const auto* const fac = you.get_faction();
    if (fac == nullptr || veh.get_owner() != fac->id) { return 0; }
    return you.get_skill_level(skill_computer) + you.get_skill_level(skill_electronics);
}

auto turret_marksmanship(const int operator_skill) -> int {
    return std::clamp(baseline_marksmanship + operator_skill / 4, baseline_marksmanship, MAX_SKILL);
}

auto auto_target_range(npc& cpu, const turret_data& gun) -> int {
    const auto marksmanship = cpu.get_skill_level(skill_gun);
    const auto dispersion_with = [&](const int level) {
        cpu.set_skill_level(skill_gun, level);
        return ranged::get_weapon_dispersion(cpu, gun.base()).max();
    };
    const auto baseline = dispersion_with(baseline_marksmanship);
    const auto dispersion = dispersion_with(marksmanship);
    if (dispersion <= 0.0) { return gun.range(); }
    const auto gain = std::max(1.0, baseline / dispersion);
    return static_cast<int>(std::min<double>(gun.range(), baseline_auto_range * gain));
}

} // namespace

auto vehicle::turrets() -> std::vector<vehicle_part*> {
    std::vector<vehicle_part*> res;

    for (auto& e : parts) {
        if (!e.is_broken() && e.base->is_gun()) { res.push_back(&e); }
    }
    return res;
}

auto vehicle::turrets(const tripoint_bub_ms& target) -> std::vector<vehicle_part*> {
    std::vector<vehicle_part*> res = turrets();
    // exclude turrets not ready to fire or where target is out of range
    res.erase(
        std::remove_if(
            res.begin(), res.end(),
            [&](const vehicle_part* e) {
                return turret_query(*e).query() != turret_data::status::ready
                    || rl_dist(bub_part_location(*e), target) > e->base->gun_range();
            }),
        res.end());
    return res;
}

auto vehicle::turret_query(vehicle_part& pt) -> turret_data {
    if (!pt.is_turret() || pt.removed || pt.is_broken()) { return turret_data(); }
    return turret_data(this, &pt);
}

auto vehicle::turret_query(const vehicle_part& pt) const -> turret_data {
    return const_cast<vehicle*>(this)->turret_query(const_cast<vehicle_part&>(pt));
}

auto vehicle::turret_query(const tripoint_abs_ms& pos) -> turret_data {
    auto res = get_parts_at(abs_to_bub(pos), "TURRET", part_status_flag::any);
    return !res.empty() ? turret_query(*res.front()) : turret_data();
}

auto vehicle::turret_query(const tripoint_abs_ms& pos) const -> turret_data {
    return const_cast<vehicle*>(this)->turret_query(pos);
}

auto vehicle::is_manual_turret(const vehicle_part& pt) const -> bool {
    const auto& parts = parts_at_relative(pt.mount, false);
    return std::any_of(parts.begin(), parts.end(), [this](int elem) {
        return part_info(elem).has_flag("MANUAL");
    });
}

auto turret_data::name() const -> std::string { return part->name(); }

auto turret_data::base() -> item& { return *part->base; }

auto turret_data::base() const -> item& { return *part->base; }

auto turret_data::ammo_remaining() const -> int {
    if (!veh || !part) { return 0; }
    if (part->info().has_flag("USE_TANKS")) { return veh->fuel_left(ammo_current()); }
    return part->base->ammo_remaining();
}

auto turret_data::ammo_capacity() const -> int {
    if (!veh || !part || part->info().has_flag("USE_TANKS")) { return 0; }
    return part->base->ammo_capacity();
}

auto turret_data::ammo_data() const -> const itype* {
    if (!veh || !part) { return nullptr; }
    if (part->info().has_flag("USE_TANKS")) {
        return ammo_current().is_null() ? nullptr : &*ammo_current();
    }
    return part->base->ammo_data();
}

auto turret_data::ammo_current() const -> itype_id {
    auto opts = ammo_options();
    if (opts.contains(part->ammo_pref)) { return part->ammo_pref; }
    if (opts.contains(part->info().default_ammo)) { return part->info().default_ammo; }
    if (opts.contains(part->base->ammo_default())) { return part->base->ammo_default(); }
    return opts.empty() ? itype_id::NULL_ID() : *opts.begin();
}

auto turret_data::ammo_options() const -> std::set<itype_id> {
    std::set<itype_id> opts;

    if (!veh || !part) { return opts; }

    if (!part->info().has_flag("USE_TANKS")) {
        if (!part->base->ammo_current().is_null()) { opts.insert(part->base->ammo_current()); }

    } else {
        for (const auto& e : veh->fuels_left()) {
            const itype* fuel = &*e.first;
            if (fuel->ammo && part->base->ammo_types().contains(fuel->ammo->type)
                && e.second >= part->base->ammo_required()) {

                opts.insert(fuel->get_id());
            }
        }
    }

    return opts;
}

auto turret_data::ammo_select(const itype_id& ammo) -> bool {
    if (!ammo_options().contains(ammo)) { return false; }

    part->ammo_pref = ammo;
    return true;
}

auto turret_data::ammo_effects() const -> std::set<ammo_effect_str_id> {
    if (!veh || !part) { return std::set<ammo_effect_str_id>(); }
    auto res = part->base->ammo_effects();
    if (part->info().has_flag("USE_TANKS") && ammo_data()) {
        res.insert(ammo_data()->ammo->ammo_effects.begin(), ammo_data()->ammo->ammo_effects.end());
    }
    return res;
}

auto turret_data::range() const -> int {
    if (!veh || !part) { return 0; }
    if (part->info().has_flag("USE_TANKS") && ammo_data()) {
        if (ammo_data()->ammo->shape) { return ammo_data()->ammo->shape->get_range(); }
        return part->base->gun_range() + ammo_data()->ammo->range;
    }
    return part->base->gun_range();
}

auto turret_data::in_range(const tripoint_abs_ms& target) const -> bool {
    if (!veh || !part) { return false; }
    int range = veh->turret_query(*part).range();
    int dist = rl_dist(bub_to_abs(veh->bub_part_location(*part)), target);
    return range >= dist;
}

auto turret_data::can_reload() const -> bool {
    if (!veh || !part || part->info().has_flag("USE_TANKS")) { return false; }
    if (part->base->magazine_default()) {
        // always allow changing of magazines
        return true;
    }
    return part->base->ammo_remaining() < part->base->ammo_capacity();
}

auto turret_data::can_unload() const -> bool {
    if (!veh || !part || part->info().has_flag("USE_TANKS")) { return false; }
    return part->base->ammo_remaining() > 0;
}

auto turret_data::query() const -> turret_data::status {
    if (!veh || !part) { return status::invalid; }

    if (part->info().has_flag("USE_TANKS")) {
        if (veh->fuel_left(ammo_current()) < part->base->ammo_required()) {
            return status::no_ammo;
        }

    } else {
        if (!part->base->ammo_sufficient()) { return status::no_ammo; }
    }

    auto ups = part->base->get_gun_ups_drain() * part->base->gun_current_mode().qty;
    if (ups > veh->fuel_left(fuel_type_battery, true)) { return status::no_power; }

    return status::ready;
}

void turret_data::prepare_fire(Character& who) {
    // prevent turrets from shooting their own vehicles
    who.add_effect(effect_on_roof, 1_turns);

    // turrets are subject only to recoil_vehicle()
    cached_recoil = who.recoil;
    who.recoil = 0;

    // set fuel tank fluid as ammo, if appropriate
    if (part->info().has_flag("USE_TANKS")) {
        auto mode = base().gun_current_mode();
        int qty = mode->ammo_required();
        int fuel_left = veh->fuel_left(ammo_current());
        mode->ammo_set(ammo_current(), std::min(qty * mode.qty, fuel_left));
    }
}

void turret_data::post_fire(Character& who, int shots) {
    // remove any temporary recoil adjustments
    who.remove_effect(effect_on_roof);
    who.recoil = cached_recoil;

    auto mode = base().gun_current_mode();

    // handle draining of vehicle tanks and UPS charges, if applicable
    if (part->info().has_flag("USE_TANKS")) {
        veh->drain(ammo_current(), mode->ammo_required() * shots);
        mode->ammo_unset();
    }

    veh->drain(fuel_type_battery, mode->get_gun_ups_drain() * shots);
}

auto turret_data::fire(Character& who, const tripoint_abs_ms& target) -> int {
    if (!veh || !part) { return 0; }
    int shots = 0;
    auto mode = base().gun_current_mode();

    prepare_fire(who);
    shots = ranged::fire_gun(
        who, abs_to_bub(target), mode.qty, *mode, nullptr, veh->mount_to_bubble(part->mount));
    post_fire(who, shots);
    return shots;
}

void vehicle::turrets_aim_and_fire_single(avatar& you) {
    std::vector<std::string> option_names;
    std::vector<vehicle_part*> options;

    // Find all turrets that are ready to fire
    for (auto& t : turrets()) {
        turret_data data = turret_query(*t);
        if (data.query() == turret_data::status::ready && !is_manual_turret(*t)) {
            option_names.push_back(t->name());
            options.push_back(t);
        }
    }

    // Select one
    if (options.empty()) {
        add_msg(m_warning, _("None of the turrets are ready to fire."));
        return;
    }
    const int idx = uilist(_("Aim which turret?"), option_names);
    if (idx < 0) { return; }
    vehicle_part* turret = options[idx];
    if (!avatar_action::will_fire_turret(you, turret_query(*turret))) { return; }

    std::vector<vehicle_part*> turrets;
    turrets.push_back(turret);
    turrets_aim_and_fire(turrets);
}

auto vehicle::turrets_aim_and_fire_mult(
    avatar& you, const turret_filter_types turret_filter, const bool show_msg) -> bool {
    std::vector<vehicle_part*> turrets = find_all_ready_turrets(turret_filter);

    if (turrets.empty()) {
        if (show_msg) {
            switch (turret_filter) {
                case turret_filter_types::BOTH:
                    add_msg(m_warning, _("Can't aim turrets: all turrets are offline."));
                    break;
                case turret_filter_types::MANUAL:
                    add_msg(
                        m_warning,
                        _("Can't aim turrets: all turrets are offline or set to automatic targeting mode."));
                    break;
                case turret_filter_types::AUTOMATIC:
                    add_msg(
                        m_warning,
                        _("Can't aim turrets: all turrets are offline or set to manual targeting mode."));
            }
        }
        return false;
    }

    for (auto turret : turrets) {
        if (!avatar_action::will_fire_turret(you, turret_query(*turret))) { return false; }
    }

    turrets_aim_and_fire(turrets);
    return true;
}

auto vehicle::turrets_aim_and_fire(std::vector<vehicle_part*>& turrets) -> int {
    int shots = 0;
    if (turrets_aim(turrets)) {
        for (vehicle_part* t : turrets) {
            bool has_target = t->target.first != t->target.second;
            if (has_target) {
                turret_data turret = turret_query(*t);
                std::unique_ptr<npc> cpu = get_targeting_npc(*t);
                shots += turret.fire(*cpu, t->target.second);
                t->reset_target(bub_to_abs(bub_part_location(*t)));
            }
        }
    }
    return shots;
}

auto vehicle::turrets_aim(std::vector<vehicle_part*>& turrets) -> bool {
    // Clear existing targets
    for (vehicle_part* t : turrets) {
        if (!turret_query(*t)) {
            debugmsg("Expected a valid vehicle turret");
            return false;
        }
        t->reset_target(bub_to_abs(bub_part_location(*t)));
    }

    // Get target
    target_handler::trajectory trajectory = target_handler::mode_turrets(g->u, *this, turrets);

    bool got_target = !trajectory.empty();
    if (got_target) {
        auto target = bub_to_abs(trajectory.back());
        // Set target for any turret in range
        for (vehicle_part* t : turrets) {
            if (turret_query(*t).in_range(target)) { t->target.second = target; }
        }

        ///\EFFECT_INT speeds up aiming of vehicle turrets
        g->u.moves = std::min(0, g->u.moves - 100 + (5 * g->u.int_cur));
    }
    return got_target;
}

auto vehicle::find_all_ready_turrets(turret_filter_types filter) -> std::vector<vehicle_part*> {
    std::vector<vehicle_part*> res;
    for (vehicle_part* t : turrets()) {
        if ((t->enabled && filter != turret_filter_types::MANUAL && !is_manual_turret(*t))
            || (!t->enabled && filter != turret_filter_types::AUTOMATIC && !is_manual_turret(*t))) {
            if (turret_query(*t).query() == turret_data::status::ready) { res.push_back(t); }
        }
    }
    return res;
}

void vehicle::turrets_set_targeting() {
    std::vector<vehicle_part*> turrets;
    std::vector<tripoint_bub_ms> locations;

    for (auto& p : parts) {
        if (p.is_turret() && !is_manual_turret(p)) {
            turrets.push_back(&p);
            locations.push_back(bub_part_location(p));
        }
    }

    pointmenu_cb callback(locations);

    int sel = 0;
    while (true) {
        uilist menu;
        menu.text = _("Set turret targeting");
        menu.callback = &callback;
        menu.selected = sel;
        menu.fselected = sel;
        menu.w_y_setup = 2;

        for (auto& p : turrets) {
            menu.addentry(
                -1, has_part(bub_part_location(*p), "TURRET_CONTROLS"), MENU_AUTOASSIGN, "%s [%s]",
                p->name(),
                p->enabled ? _("auto -> manual")
                : has_part(bub_part_location(*p), "TURRET_CONTROLS")
                    ? _("manual -> auto")
                    : _("manual (turret control unit required for auto mode)"));
        }

        menu.query();
        if (menu.ret < 0 || static_cast<size_t>(menu.ret) >= turrets.size()) { break; }

        sel = menu.ret;
        if (has_part(tripoint_bub_ms(locations[sel]), "TURRET_CONTROLS")) {
            turrets[sel]->enabled = !turrets[sel]->enabled;
        } else {
            turrets[sel]->enabled = false;
        }

        for (const vpart_reference& vp : get_avail_parts("TURRET_CONTROLS")) {
            vehicle_part& e = vp.part();
            if (e.mount == turrets[sel]->mount) { e.enabled = turrets[sel]->enabled; }
        }

        // clear the turret's current targets to prevent unwanted auto-firing
        auto pos = bub_to_abs(locations[sel]);
        turrets[sel]->reset_target(pos);
    }
}

void vehicle::turrets_set_mode() {
    std::vector<vehicle_part*> turrets;
    std::vector<tripoint_bub_ms> locations;

    for (auto& p : parts) {
        if (p.base->is_gun() && !is_manual_turret(p)) {
            turrets.push_back(&p);
            locations.push_back(bub_part_location(p));
        }
    }

    pointmenu_cb callback(locations);

    int sel = 0;
    while (true) {
        uilist menu;
        menu.text = _("Set turret firing modes");
        menu.callback = &callback;
        menu.selected = sel;
        menu.fselected = sel;
        menu.w_y_setup = 2;

        for (auto& p : turrets) {
            menu.addentry(-1, true, MENU_AUTOASSIGN, "%s [%s]", p->name(),
                          p->base->gun_current_mode().tname());
        }

        menu.query();
        if (menu.ret < 0 || static_cast<size_t>(menu.ret) >= turrets.size()) { break; }

        sel = menu.ret;
        turrets[sel]->base->gun_cycle_mode();
    }
}

auto vehicle::get_targeting_npc(const vehicle_part& pt) -> std::unique_ptr<npc> {
    // Make a fake NPC to represent the targeting system
    std::unique_ptr<npc> cpu = std::make_unique<npc>();
    cpu->set_fake(true);
    cpu->name = string_format(_("The %s turret"), pt.get_base().tname(1));
    // turrets are subject only to recoil_vehicle()
    cpu->recoil = 0;

    // These might all be affected by vehicle part damage, weather effects, etc.
    cpu->set_skill_level(pt.get_base().gun_skill(), 10);
    cpu->set_skill_level(skill_gun, turret_marksmanship(turret_operator_skill(*this)));

    cpu->str_cur = 20;
    cpu->dex_cur = 10;
    cpu->per_cur = 15;
    cpu->setpos(bub_part_location(pt));
    if (has_part(bub_part_location(pt), "LASER_DESIGNATOR")) {
        if (fuel_left(fuel_type_battery, true) >= 1) {
            cpu->set_mutation(trait_LASER_GUIDED);
            discharge_battery(1);
        } else {
            add_msg(m_warning, _("Insufficient power, laser targeting not engaged."));
        }
    }
    // Assume vehicle turrets are friendly to the player.
    cpu->set_attitude(NPCATT_FOLLOW);
    cpu->set_fac(faction_id("your_followers"));
    cpu->set_fac(get_owner());
    return cpu;
}

auto vehicle::automatic_fire_turret(vehicle_part& pt) -> int {
    turret_data gun = turret_query(pt);

    int shots = 0;

    // Try to automatically reload if out of ammo and autoloader is present
    if (gun.query() == turret_data::status::no_ammo) {
        vehicle_funcs::try_autoload_turret(*this, pt);
        // Refresh turret data after potential reload
        gun = turret_query(pt);
    }

    if (gun.query() != turret_data::status::ready) { return shots; }

    // The position of the vehicle part.
    auto pos = bub_part_location(pt);

    // Create the targeting computer's npc
    std::unique_ptr<npc> cpu = get_targeting_npc(pt);

    int area = max_aoe_size(gun.ammo_effects());
    if (area > 0) {
        // Pad a bit for less friendly fire
        area += area == 1 ? 1 : 2;
    }

    const bool u_see = g->u.sees(pos);
    const bool u_hear = !g->u.is_deaf();
    // The current target of the turret.
    auto& target = pt.target;
    if (target.first == target.second) {
        // Manual target not set, find one automatically.
        // BEWARE: Calling turret_data.fire on tripoint min coordinates starts a crash
        //      triggered at `trajectory.insert( trajectory.begin(), source )` at ranged.cpp:236
        pt.reset_target(bub_to_abs(pos));

        const auto range = auto_target_range(*cpu, gun);

        // Check if weapon leaves dangerous trail (e.g., lasers)
        const auto ammo_fx = gun.ammo_effects();
        const bool has_trail = std::ranges::any_of(ammo_fx, [](const ammo_effect_str_id& ae) {
            return ae->trail_field_type && ae->trail_field_type != fd_null;
        });

        auto res = creature_functions::
            auto_find_hostile_target(*cpu, {.range = range, .trail = has_trail, .area = area});
        if (!res) {
            const int boo_hoo = res.error();
            if (boo_hoo) {
                cpu->name = string_format(pgettext("vehicle turret", "The %s"), pt.name());
                // check if the player can see or hear then print chooses a message accordingly
                if (u_see && u_hear) {
                    add_msg(
                        m_warning,
                        vgettext("%s points in your direction and emits an IFF warning beep.",
                                 "%s points in your direction and emits %d annoyed sounding beeps.",
                                 boo_hoo),
                        cpu->name, boo_hoo);
                } else if (u_hear) {
                    add_msg(m_warning,
                            vgettext("You hear a warning beep.",
                                     "You hear %d annoyed sounding beeps.", boo_hoo),
                            boo_hoo);
                } else if (u_see) {
                    add_msg(m_warning, _("%s points in your direction."), cpu->name);
                }
            }
            return shots;
        }

        target.second = res.value().get().abs_pos();

    } else {
        // Target is already set, make sure we didn't move after aiming (it's a bug if we did).
        if (bub_to_abs(pos) != target.first) {
            target.second = target.first;
            debugmsg("%s moved after aiming but before it could fire.", cpu->name);
            return shots;
        }
    }

    // Get the turret's target and reset it
    auto targ = target.second;
    pt.reset_target(bub_to_abs(pos));

    shots = gun.fire(*cpu, targ);

    if (shots && u_see && !g->u.sees(abs_to_bub(targ))) {
        add_msg(_("The %1$s fires its %2$s!"), name, pt.name());
    }

    return shots;
}
