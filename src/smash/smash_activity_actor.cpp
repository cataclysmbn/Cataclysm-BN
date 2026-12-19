#include "smash/smash_activity_actor.h"

#include "avatar.h"
#include "calendar.h"
#include "character.h"
#include "json.h"
#include "map/map.h"
#include "messages.h"
#include "monster.h"
#include "mtype.h"
#include "player_activity.h"
#include "smash/smash.h"
#include "translations.h"
#include "ui.h"

namespace {

const activity_id ACT_WAIT_STAMINA("ACT_WAIT_STAMINA");

/// Longest rest before smashing goes on; the rest ends sooner when stamina is full.
constexpr auto max_rest = 30_minutes;

auto query_low_stamina_choice() -> smash_low_stamina_choice {
    auto menu = uilist();
    menu.text = _("You are getting tired.  What do you want to do?");
    menu.entries.emplace_back(
        static_cast<int>(smash_low_stamina_choice::rest), true, 'r',
        _("Rest when tired, then keep smashing"));
    menu.entries.emplace_back(
        static_cast<int>(smash_low_stamina_choice::keep_smashing), true, 'k',
        _("Keep smashing without rest"));
    menu.entries.emplace_back(
        static_cast<int>(smash_low_stamina_choice::stop), true, 's', _("Stop smashing"));
    menu.query();
    if (menu.ret < 0) { return smash_low_stamina_choice::stop; }
    return static_cast<smash_low_stamina_choice>(menu.ret);
}

/// Put the smash activity in the backlog and wait until stamina is full.
/// The smash activity resumes when the wait ends.
auto rest_then_resume(player_activity& act, Character& who) -> void {
    act.auto_resume = true;
    auto wait = std::make_unique<player_activity>(ACT_WAIT_STAMINA, to_moves<int>(max_rest));
    wait->values.push_back(who.get_stamina_max());
    who.assign_activity(std::move(wait));
}

} // namespace

auto smash_activity_actor::start(player_activity& /*act*/, Character& /*who*/) -> void {
    // Smashing goes on until the target is destroyed, so there is no fixed duration.
    progress.dummy();
}

auto smash_activity_actor::low_stamina_choice() -> smash_low_stamina_choice {
    if (stamina_choice == smash_low_stamina_choice::ask) {
        stamina_choice = preset_choice.value_or(smash_low_stamina_choice::ask);
        if (stamina_choice == smash_low_stamina_choice::ask) {
            stamina_choice = query_low_stamina_choice();
        }
    }
    return stamina_choice;
}

auto smash_activity_actor::do_turn(player_activity& act, Character& who) -> void {
    if (!who.is_avatar()) {
        act.set_to_null();
        return;
    }
    auto& you = get_avatar();
    auto& here = get_map();
    const auto pos = abs_to_bub(target);
    if (!here.inbounds(pos) || pos.z() != you.bub_pos().z()
        || square_dist(pos, you.bub_pos()) > 1) {
        act.set_to_null();
        return;
    }
    if (!smash::can_destroy(here, pos, smash::smash_strength(you))) {
        you.add_msg_if_player(
            m_info, _("You can't damage the %s any further."), smash::target_name(here, pos));
        act.set_to_null();
        return;
    }
    if (!smash::is_low_stamina(you)) {
        rested = false;
    } else if (rested) {
        // A full rest did not bring stamina back, so another rest would not either.
        you.add_msg_if_player(m_bad, _("You can't catch your breath, so you stop smashing."));
        act.set_to_null();
        return;
    } else {
        switch (low_stamina_choice()) {
            case smash_low_stamina_choice::rest:
                rested = true;
                rest_then_resume(act, you);
                return;
            case smash_low_stamina_choice::stop:
                you.add_msg_if_player(m_info, _("You stop smashing."));
                act.set_to_null();
                return;
            case smash_low_stamina_choice::ask:
            case smash_low_stamina_choice::keep_smashing:
                break;
        }
    }
    if (!smash::mount_can_smash(you)) {
        act.set_to_null();
        return;
    }
    if (you.is_mounted() && you.mounted_creature->has_flag(MF_RIDEABLE_MECH)) {
        you.mounted_creature->use_mech_power(-3);
    }

    const auto result = smash::hit(you, pos, false);
    if (!result.did_bash || result.destroyed || result.stop) { act.set_to_null(); }
}

auto smash_activity_actor::finish(player_activity& act, Character& /*who*/) -> void {
    act.set_to_null();
}

auto smash_activity_actor::serialize(JsonOut& jsout) const -> void {
    jsout.start_object();
    jsout.member("progress", progress);
    jsout.member("target", target);
    jsout.member("stamina_choice", static_cast<int>(stamina_choice));
    jsout.member("rested", rested);
    jsout.end_object();
}

auto smash_activity_actor::deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor> {
    auto actor = std::make_unique<smash_activity_actor>(tripoint_abs_ms::zero());
    auto data = jsin.get_object();
    data.read("progress", actor->progress);
    data.read("target", actor->target);
    auto choice = 0;
    data.read("stamina_choice", choice);
    const auto known_choice =
        choice >= static_cast<int>(smash_low_stamina_choice::ask)
        && choice <= static_cast<int>(smash_low_stamina_choice::stop);
    actor->stamina_choice =
        known_choice ? static_cast<smash_low_stamina_choice>(choice) : smash_low_stamina_choice::ask;
    data.read("rested", actor->rested);
    return actor;
}
