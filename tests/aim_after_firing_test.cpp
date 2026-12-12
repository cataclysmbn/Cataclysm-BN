#include "activity_actor_definitions.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "item.h"
#include "json.h"
#include "map_helpers.h"
#include "monster.h"
#include "options_helpers.h"
#include "player_activity.h"
#include "player_helpers.h"
#include "ranged.h"
#include "ranged/aim_until_ready.h"
#include "state_helpers.h"

#include <memory>
#include <sstream>

namespace {

constexpr auto shooter_pos = tripoint_bub_ms(60, 60, 0);
const auto act_aim = activity_id("ACT_AIM");

auto set_up_shooter() -> avatar& { // *NOPAD*
    clear_all_state();
    g->place_player(shooter_pos);
    return get_avatar();
}

/// Fires the wielded gun at `target` through aim_activity_actor::finish(), like a confirmed shot.
auto fire_through_aim_activity(avatar& you, const tripoint_bub_ms& target) -> void {
    auto actor = aim_activity_actor::use_wielded();
    auto& aim = *actor;
    aim.fin_trajectory = {target};
    auto act = player_activity(std::move(actor));
    you.recoil = 0;
    aim.finish(act, you);
}

auto serialize_json(const player_activity& act) -> std::string {
    auto out = std::ostringstream();
    auto jsout = JsonOut(out);
    act.serialize(jsout);
    return out.str();
}

auto deserialize_json(const std::string& text, player_activity& act) -> void {
    auto in = std::istringstream(text);
    auto jsin = JsonIn(in);
    act.deserialize(jsin);
}

/// Reads `keep_last_target` of the aim actor from the saved JSON of `act`.
auto saved_keep_last_target(const player_activity& act) -> bool {
    auto in = std::istringstream(serialize_json(act));
    auto jsin = JsonIn(in);
    auto saved = jsin.get_object();
    saved.allow_omitted_members();
    auto actor = saved.get_object("actor");
    actor.allow_omitted_members();
    auto data = actor.get_object("actor_data");
    data.allow_omitted_members();
    return data.get_bool("keep_last_target", false);
}

} // namespace

/// Checks that aim mode stays after the shot target is gone while another hostile is in range.
/// A killed target leaves an empty tile, so the shot goes to an empty tile 5 tiles east.
/// A zombie 10 tiles north must keep the player in ACT_AIM.
TEST_CASE("aim_after_firing_keeps_aiming_after_kill", "[ranged][aiming]") {
    const auto opt = override_option("AIM_AFTER_FIRING", "true");
    auto& you = set_up_shooter();
    arm_character(you, "glock_19");
    spawn_test_monster("mon_zombie", shooter_pos + point(0, -10));
    set_time(calendar::turn_zero + 12_hours);

    fire_through_aim_activity(you, shooter_pos + point(5, 0));

    REQUIRE(you.activity);
    CHECK(you.activity->id() == act_aim);
}

/// Checks that aiming again after a shot starts on the last target, also after a save and load.
/// "Initial aim target" is "Closest creature", so only the mark from finish() keeps the last
/// target. The new ACT_AIM must have keep_last_target set, before and after a JSON round trip.
TEST_CASE("aim_after_firing_keeps_last_target", "[ranged][aiming]") {
    const auto aim_again = override_option("AIM_AFTER_FIRING", "true");
    const auto closest = override_option("RETARGET_MODE", "CLOSEST");
    auto& you = set_up_shooter();
    arm_character(you, "glock_19");
    spawn_test_monster("mon_zombie", shooter_pos + point(0, -10));
    set_time(calendar::turn_zero + 12_hours);

    fire_through_aim_activity(you, shooter_pos + point(5, 0));

    REQUIRE(you.activity);
    CHECK(saved_keep_last_target(*you.activity));
    auto loaded = player_activity();
    deserialize_json(serialize_json(*you.activity), loaded);
    CHECK(saved_keep_last_target(loaded));
}

/// Checks that aim mode uses the range of the current gun mode, not the base gun.
/// M4A1 range is 36 and M433 grenade range is 60. test_m203_10 holds 10 grenades,
/// so it is still loaded after the shot. A zombie 50 tiles east must keep ACT_AIM.
TEST_CASE("aim_after_firing_uses_underbarrel_range", "[ranged][aiming]") {
    const auto opt = override_option("AIM_AFTER_FIRING", "true");
    auto& you = set_up_shooter();
    arm_character(you, "m4a1", {"test_m203_10"});
    auto& gun = you.primary_weapon();
    REQUIRE(gun.gun_set_mode(gun_mode_id("TEST_M203_10_DEFAULT")));
    auto* launcher = gun.gun_current_mode().target;
    auto grenades = item::spawn(launcher->ammo_default(), calendar::turn, 10);
    auto& grenade_stack = *grenades;
    you.i_add(std::move(grenades));
    REQUIRE(launcher->reload(you, grenade_stack, 10));
    REQUIRE(gun.gun_range(&you) < 50);
    REQUIRE(gun.gun_current_mode().target->gun_range(&you) >= 50);
    spawn_test_monster("mon_zombie", shooter_pos + point(50, 0));
    set_time(calendar::turn_zero + 12_hours);

    fire_through_aim_activity(you, shooter_pos + point(-40, 0));

    REQUIRE(you.activity);
    CHECK(you.activity->id() == act_aim);
}

/// Checks that aiming ends after the shot when no hostile is left.
/// The shot goes to an empty tile. The next aim turn must stop with no ACT_AIM left.
TEST_CASE("aim_after_firing_stops_without_targets", "[ranged][aiming]") {
    const auto opt = override_option("AIM_AFTER_FIRING", "true");
    auto& you = set_up_shooter();
    arm_character(you, "glock_19");

    fire_through_aim_activity(you, shooter_pos + point(5, 0));
    if (you.activity) { you.activity->do_turn(you); }

    CHECK_FALSE(you.activity);
}

/// Checks that pressing fire with aim already at its cap does not spend the turn.
/// Recoil 5 is above threshold 3 but equals the aim cap 5, so more aiming cannot help.
/// aim_until_ready must keep all 100 moves for the shot.
TEST_CASE("aim_until_ready_keeps_moves_when_already_aimed", "[ranged][aiming]") {
    auto& you = set_up_shooter();
    arm_character(you, "glock_19");
    you.recoil = 5;
    you.set_moves(100);

    ranged::aim_until_ready(
        you,
        {.relevant = you.primary_weapon(), .threshold = 3, .sight_dispersion = 0, .min_recoil = 5});

    CHECK(you.get_moves() == 100);
}

/// Checks that precise aim at an empty tile is ready when aim stops at the aim cap.
/// Without a visible creature the cap is the angle of one tile, above the precise threshold.
/// Recoil starts 1 below the cap, so aim_until_ready spends no moves and aim must be ready.
/// When aim is not ready and moves are left, one press of `p` runs aim-and-fire 12 times in the
/// same turn and then drops the shot.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10445
TEST_CASE("precise_aim_at_empty_tile_is_ready_at_aim_cap", "[ranged][aiming]") {
    auto& you = set_up_shooter();
    arm_character(you, "glock_19");
    const auto& gun = you.primary_weapon();
    const auto precise = ranged::get_aim_types(you, gun).back();
    REQUIRE(precise.action == "PRECISE_SHOT");
    const auto opts = ranged::aim_until_ready_options{
        .relevant = gun,
        .threshold = precise.threshold,
        .sight_dispersion = ranged::effective_dispersion(you, gun.sight_dispersion()),
        .min_recoil = ranged::calculate_aim_cap(you, shooter_pos + point(5, 0)),
    };
    REQUIRE(opts.min_recoil > precise.threshold + 1);
    you.recoil = MAX_RECOIL;
    CHECK_FALSE(ranged::aim_is_ready(you, opts));
    you.recoil = opts.min_recoil - 1;
    you.set_moves(100);

    ranged::aim_until_ready(you, opts);

    CHECK(you.get_moves() == 100);
    CHECK(ranged::aim_is_ready(you, opts));
}

/// Checks that aim mode after a bionic gun shot needs bionic power for the next shot.
/// Each Chain Lightning shot costs 10 kJ.
/// With 15 kJ the player has 5 kJ after the shot, so ACT_AIM must end.
/// With 25 kJ the player has 15 kJ after the shot, so ACT_AIM must stay.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5803
TEST_CASE(
    "aim_after_firing_stops_without_bionic_power_for_next_shot", "[ranged][aiming][bionics]") {
    const auto [power, keeps_aiming] = GENERATE(table<int, bool>({{15, false}, {25, true}}));
    const auto opt = override_option("AIM_AFTER_FIRING", "true");
    auto& you = set_up_shooter();
    you.set_max_power_level(100_kJ);
    you.set_power_level(units::from_kilojoule(power));
    auto actor = aim_activity_actor::use_bionic(item::spawn(itype_id("bio_lightning")), 10_kJ);
    auto& aim = *actor;
    aim.fin_trajectory = {shooter_pos + point(5, 0)};
    auto act = player_activity(std::move(actor));

    aim.finish(act, you);

    CHECK(you.get_power_level() == units::from_kilojoule(power - 10));
    CHECK((you.activity && you.activity->id() == act_aim) == keeps_aiming);
}
