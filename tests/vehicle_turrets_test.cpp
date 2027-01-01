#include "../src/map/map.h"
#include "../src/vehicle/vehicle_part.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "faction.h"
#include "game.h"
#include "game/creature_functions.h"
#include "item.h"
#include "item/ammo.h"
#include "itype.h"
#include "map_helpers.h"
#include "monster.h"
#include "npc.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"
#include "utils/string_id.h"
#include "value_ptr.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_functions.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <utility>
#include <vector>

static auto turret_types() -> std::vector<const vpart_info*> {
    std::vector<const vpart_info*> res;

    for (const auto& vp : vpart_info::get_all()) {
        if (vp.has_flag("TURRET")) { res.push_back(&vp); }
    }

    return res;
}

static auto biggest_tank(const itype_id& ammo) -> const vpart_info* {
    std::vector<const vpart_info*> res;

    for (const auto& vp : vpart_info::get_all()) {
        if (item::spawn_temporary(vp.item)->can_reload_with(ammo)) { res.push_back(&vp); }
    }

    if (res.empty()) { return nullptr; }

    return *std::ranges::max_element(res, {}, &vpart_info::size);
}

static auto update_player_visibility_cache(map& here, const tripoint_bub_ms& player_pos) -> void {
    here.invalidate_map_cache(player_pos.z());
    here.build_map_cache(player_pos.z());
    here.update_visibility_cache(player_pos.z());
}

TEST_CASE("vehicle_turret", "[vehicle][gun][magazine][.]") {
    clear_all_state();
    map& here = get_map();
    avatar& player_character = get_avatar();
    for (auto e : turret_types()) {
        SECTION(e->name()) {
            vehicle* veh =
                here.add_vehicle(vproto_id("none"), tripoint_bub_ms(65, 65, 0), 270_degrees, 0, 0);
            REQUIRE(veh);

            const int idx = veh->install_part(tripoint_mnt_veh::zero(), e->get_id(), true);
            REQUIRE(idx >= 0);

            REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("storage_battery"), true)
                    >= 0);
            veh->charge_battery(10000);

            auto& gun = veh->part(idx).get_base();
            const auto ammo = gun.ammo_default();

            if (veh->part_flag(idx, "USE_TANKS")) {
                auto* tank = biggest_tank(ammo);
                REQUIRE(tank);
                INFO(tank->get_id().str());

                auto tank_idx = veh->install_part(tripoint_mnt_veh::zero(), tank->get_id(), true);
                REQUIRE(tank_idx >= 0);
                REQUIRE(veh->part(tank_idx).ammo_set(ammo));

            } else if (!ammo.is_null()) {
                veh->part(idx).ammo_set(ammo);
            }

            auto qry = veh->turret_query(veh->part(idx));
            REQUIRE(qry);
            REQUIRE(qry.query() == turret_data::status::ready);
            REQUIRE(qry.range() > 0);

            player_character.setpos(veh->bub_part_location(idx));
            REQUIRE(
                qry.fire(player_character, player_character.abs_pos() + point_rel_ms(qry.range(), 0))
                > 0);

            here.destroy_vehicle(veh);
        }
    }
}

TEST_CASE("vehicle_turret_autoloader_integral_magazine", "[vehicle][gun][turret][autoload]") {
    clear_all_state();
    map& here = get_map();
    vehicle* veh =
        here.add_vehicle(vproto_id("none"), tripoint_bub_ms(65, 65, 0), 270_degrees, 0, 0);
    REQUIRE(veh);

    const auto turret_part_id = vpart_id("mounted_rebar_rifle");
    const auto autoloader_part_id = vpart_id("turret_autoloader");
    const auto cargo_part_id = vpart_id("box");
    const auto battery_part_id = vpart_id("storage_battery");

    const auto turret_index = veh->install_part(tripoint_mnt_veh::zero(), turret_part_id, true);
    REQUIRE(turret_index >= 0);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), autoloader_part_id, true) >= 0);
    const auto cargo_index = veh->install_part(tripoint_mnt_veh::zero(), cargo_part_id, true);
    REQUIRE(cargo_index >= 0);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), battery_part_id, true) >= 0);
    veh->charge_battery(10000);

    vehicle_part& turret_part = veh->part(turret_index);
    item& gun = turret_part.get_base();
    REQUIRE(gun.magazine_integral());
    const auto ammo_capacity = gun.ammo_capacity();
    REQUIRE(ammo_capacity > 1);

    const auto ammo_id = itype_id("rebar_rail");
    gun.ammo_set(ammo_id, 0);
    const auto ammo_stack = ammo_capacity * 2;
    auto remaining = veh->add_item(cargo_index, item::spawn(ammo_id, calendar::turn, ammo_stack));
    REQUIRE(!remaining);

    auto current_ammo = gun.ammo_remaining();
    auto last_ammo = current_ammo;
    auto tries = 0;
    const auto max_tries = ammo_capacity * 2;
    while (current_ammo < ammo_capacity && tries < max_tries) {
        calendar::turn += 1_minutes;
        vehicle_funcs::try_autoload_turret(*veh, turret_part);
        current_ammo = gun.ammo_remaining();
        if (current_ammo > last_ammo) {
            last_ammo = current_ammo;
            tries = 0;
        } else {
            ++tries;
        }
    }
    REQUIRE(gun.ammo_remaining() == ammo_capacity);
}

TEST_CASE("vehicle_turret_iff_protects_followers_in_line_of_fire", "[vehicle][turret][npc][iff]") {
    clear_all_state();
    build_test_map(ter_id("t_dirt"));
    map& here = get_map();
    set_time(calendar::turn_zero + 12_hours);

    const auto shooter_pos = tripoint_bub_ms(60, 60, 0);
    avatar& shooter = get_avatar();
    shooter.setpos(shooter_pos);
    shooter.set_body();

    const auto follower_pos = shooter_pos + point(3, 0);
    npc& follower = spawn_npc(follower_pos, "thug");
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    REQUIRE(follower.is_player_ally());
    REQUIRE(shooter.attitude_to(follower) == Attitude::A_FRIENDLY);

    const auto hostile_pos = shooter_pos + point(8, 0);
    monster& hostile = spawn_test_monster("mon_zombie_tough", hostile_pos);
    update_player_visibility_cache(here, shooter_pos);
    REQUIRE(shooter.sees(hostile));

    const auto target = creature_functions::
        auto_find_hostile_target(shooter, {.range = 20, .trail = false, .area = 0});
    REQUIRE_FALSE(target.has_value());
    CHECK(target.error() == 1);
}

TEST_CASE("vehicle_turret_iff_allows_clear_shots", "[vehicle][turret][npc][iff]") {
    clear_all_state();
    build_test_map(ter_id("t_dirt"));
    map& here = get_map();
    set_time(calendar::turn_zero + 12_hours);

    const auto shooter_pos = tripoint_bub_ms(60, 60, 0);
    avatar& shooter = get_avatar();
    shooter.setpos(shooter_pos);
    shooter.set_body();

    const auto follower_pos = shooter_pos + point(0, 5);
    npc& follower = spawn_npc(follower_pos, "thug");
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    REQUIRE(follower.is_player_ally());

    const auto hostile_pos = shooter_pos + point(8, 0);
    monster& hostile = spawn_test_monster("mon_zombie_tough", hostile_pos);
    update_player_visibility_cache(here, shooter_pos);
    REQUIRE(shooter.sees(hostile));

    const auto target = creature_functions::
        auto_find_hostile_target(shooter, {.range = 20, .trail = false, .area = 0});
    REQUIRE(target.has_value());
    CHECK(&target->get() == &hostile);
}

namespace {

struct auto_turret_shots_options {
    int computer_skill = 0;
    int electronics_skill = 0;
    int target_distance = 0;
};

auto auto_turret_shots(const auto_turret_shots_options& opts) -> int {
    clear_all_state();
    build_test_map(ter_id("t_dirt"));
    auto& here = get_map();
    set_time(calendar::turn_zero + 12_hours);

    const auto turret_pos = tripoint_bub_ms(40, 60, 0);
    auto& you = get_avatar();
    you.setpos(turret_pos + point(0, 10));
    you.set_body();
    you.set_skill_level(skill_id("computer"), opts.computer_skill);
    you.set_skill_level(skill_id("electronics"), opts.electronics_skill);
    REQUIRE(you.get_faction() != nullptr);

    auto* const veh = here.add_vehicle(vproto_id("none"), turret_pos, 270_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    veh->set_owner(you.get_faction()->id);

    const auto idx = veh->install_part(tripoint_mnt_veh::zero(), vpart_id("mounted_m60"), true);
    REQUIRE(idx >= 0);
    auto& turret = veh->part(idx);
    turret.ammo_set(turret.get_base().ammo_default());
    REQUIRE(veh->turret_query(turret).query() == turret_data::status::ready);
    REQUIRE(veh->turret_query(turret).range() > 40);

    spawn_test_monster("mon_zombie_tough", turret_pos + point(opts.target_distance, 0));
    update_player_visibility_cache(here, you.bub_pos());

    return veh->automatic_fire_turret(turret);
}

} // namespace

/// An automatic turret looks for targets in 20 tiles when its owner has no skill.
/// The computers and electronics skills of the owner lower the dispersion of the turret, and the
/// search range grows by the same factor. The test puts a zombie at a set distance from an M60
/// turret and counts the shots that the turret fires in one turn.
TEST_CASE("vehicle_turret_auto_range_scales_with_owner_skill", "[vehicle][turret]") {
    SECTION("an unskilled owner keeps the 20 tile range") {
        CHECK(auto_turret_shots({.target_distance = 20}) > 0);
        CHECK(auto_turret_shots({.target_distance = 28}) == 0);
    }
    SECTION("one skill alone gives a part of the bonus") {
        CHECK(auto_turret_shots({.computer_skill = 10, .target_distance = 22}) > 0);
        CHECK(auto_turret_shots({.electronics_skill = 10, .target_distance = 22}) > 0);
        CHECK(auto_turret_shots({.computer_skill = 10, .target_distance = 28}) == 0);
    }
    SECTION("both skills together give the full bonus") {
        CHECK(auto_turret_shots(
                  {.computer_skill = 10, .electronics_skill = 10, .target_distance = 28})
              > 0);
    }
    SECTION("the extended range has a limit below the gun range") {
        CHECK(auto_turret_shots(
                  {.computer_skill = 10, .electronics_skill = 10, .target_distance = 40})
              == 0);
    }
}
