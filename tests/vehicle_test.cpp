#include "../src/map/map.h"
#include "../src/overmap/overmapbuffer.h"
#include "../src/vehicle/vehicle_part.h"
#include "../src/vehicle/vpart_position.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "creature_tracker.h"
#include "debug.h"
#include "enums.h"
#include "game.h"
#include "game/damage.h"
#include "game_constants.h"
#include "item.h"
#include "json.h"
#include "map_helpers.h"
#include "mongroup.h"
#include "monster.h"
#include "options_helpers.h"
#include "state_helpers.h"
#include "trap.h"
#include "type_id.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_wait.h"
#include "vehicle/vpart_range.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

const auto horde_spawn_test_group = mongroup_id("GROUP_ZOMBIE");
const auto horde_spawn_test_monster = mtype_id("mon_zombie");

struct horde_vehicle_spawn_options {
    bool owned = false;
    bool tracked = false;
};

struct horde_vehicle_spawn_fixture {
    std::set<tripoint_abs_ms> vehicle_points;
    mongroup* horde = nullptr;
};

auto point_has_monster(const tripoint_abs_ms& p) -> bool {
    return g->critter_tracker->find(p) != nullptr;
}

auto vehicle_points_contain_monster(const std::set<tripoint_abs_ms>& vehicle_points) -> bool {
    return std::ranges::any_of(vehicle_points, point_has_monster);
}

auto make_horde_vehicle_spawn_fixture(const horde_vehicle_spawn_options& options)
    -> horde_vehicle_spawn_fixture {
    clear_all_state();
    ACTIVE_OVERMAP_BUFFER.clear();

    auto& here = get_map();
    auto& you = get_avatar();
    const auto target_submap = tripoint_bub_sm(g_half_mapsize, g_half_mapsize, 0);
    const auto target_submap_abs = map_local_to_abs(here, target_submap);
    const auto target_submap_origin = project_to<coords::ms>(target_submap);
    const auto target_submap_end = target_submap_origin + tripoint(SEEX - 1, SEEY - 1, 0);
    const auto vehicle_origin = target_submap_origin + tripoint(SEEX / 2, SEEY / 2, 0);

    you.setpos(map_local_to_abs(here, target_submap_origin));
    const auto veh = here.add_vehicle(vproto_id("car"), vehicle_origin, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);

    auto group = mongroup(horde_spawn_test_group, target_submap_abs, 1, 0);
    group.horde = true;
    group.interest = 10;
    group.monsters.emplace_back(horde_spawn_test_monster);

    ACTIVE_OVERMAP_BUFFER.get(project_remain<coords::om>(target_submap_abs).quotient);
    auto target_groups = ACTIVE_OVERMAP_BUFFER.groups_at(target_submap_abs);
    std::ranges::for_each(target_groups, [](mongroup* const target_group) {
        target_group->clear();
    });
    ACTIVE_OVERMAP_BUFFER.discard_monster_map(target_submap_abs);

    const auto horde = ACTIVE_OVERMAP_BUFFER.create_horde(group);
    REQUIRE(horde != nullptr);

    if (options.owned) { veh->set_owner(you); }
    if (options.tracked) { veh->toggle_tracking(); }

    const auto vehicle_points = veh->get_points(true);
    const auto horde_spawn_blocking_terrain = ter_id("t_wall");
    std::ranges::for_each(
        here.points_in_rectangle(target_submap_origin, target_submap_end), [&](const auto& p) {
            if (!vehicle_points.contains(map_local_to_abs(here, p))) {
                here.ter_set(p, horde_spawn_blocking_terrain);
            }
        });
    here.invalidate_map_cache(target_submap.z());
    here.build_map_cache(target_submap.z(), true);

    return horde_vehicle_spawn_fixture{.vehicle_points = vehicle_points, .horde = horde};
}

auto vehicle_with_legacy_pivot_json() -> std::string {
    return R"json(
           {
           "type": "none",
           "posx": 5,
           "posy": 6,
           "om_id": 0,
           "faceDir": 180,
           "moveDir": 180,
           "turn_dir": 180,
           "velocity": 0,
           "falling": false,
           "floating": false,
           "flying": false,
           "cruise_velocity": 0,
           "vertical_velocity": 0,
           "name": "legacy pivot test vehicle",
           "owner": "",
           "old_owner": "",
           "parts": [
           {
           "id": "frame_horizontal",
           "mount_dx": 0,
           "mount_dy": 0,
           "open": false,
           "direction": 0,
           "blood": 0,
           "proxy_part_id": "null",
           "proxy_sym": 0,
           "enabled": false,
           "flags": 0,
           "passenger_id": -1,
           "crew_id": -1,
           "items": [],
           "ammo_pref": "null",
           "part_color": [ 0, 0, 0, 0 ]
       }
           ],
           "pivot": [ -1, 0 ],
           "zones": []
       }
           )json";
}

auto vehicle_with_invalid_part_and_legacy_pivot_json() -> std::string {
    return R"json(
           {
           "type": "none",
           "posx": 5,
           "posy": 6,
           "om_id": 0,
           "faceDir": 180,
           "moveDir": 180,
           "turn_dir": 180,
           "velocity": 0,
           "falling": false,
           "floating": false,
           "flying": false,
           "cruise_velocity": 0,
           "vertical_velocity": 0,
           "name": "legacy pivot invalid part test vehicle",
           "owner": "",
           "old_owner": "",
           "parts": [
           {
           "id": "missing_saved_vehicle_part",
           "mount_dx": 99,
           "mount_dy": 99,
           "open": false,
           "direction": 0,
           "blood": 0,
           "proxy_part_id": "null",
           "proxy_sym": 0,
           "enabled": false,
           "flags": 0,
           "passenger_id": -1,
           "crew_id": -1,
           "items": [],
           "ammo_pref": "null",
           "part_color": [ 0, 0, 0, 0 ]
       },
           {
           "id": "frame_horizontal",
           "mount_dx": 0,
           "mount_dy": 0,
           "open": false,
           "direction": 0,
           "blood": 0,
           "proxy_part_id": "null",
           "proxy_sym": 0,
           "enabled": false,
           "flags": 0,
           "passenger_id": -1,
           "crew_id": -1,
           "items": [],
           "ammo_pref": "null",
           "part_color": [ 0, 0, 0, 0 ]
       }
           ],
           "pivot": [ -1, 0 ],
           "zones": []
       }
           )json";
}

} // namespace

TEST_CASE("vehicle_cargo_uses_full_part_volume", "[vehicle][cargo][volume]") {
    clear_map();

    auto& here = get_map();
    const auto vehicle_origin = tripoint_bub_ms(60, 60, 0);
    auto* veh_ptr = here.add_vehicle(vproto_id("none"), vehicle_origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE(veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);

    const auto cargo_index =
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("test_large_cargo_space"), true);
    REQUIRE(cargo_index >= 0);

    CHECK(veh_ptr->max_volume(cargo_index) == 3000000_liter);
    CHECK(veh_ptr->free_volume(cargo_index) == 3000000_liter);
}

TEST_CASE("vehicle deserialize accepts legacy two coordinate pivot", "[vehicle][save]") {
    auto json = std::istringstream(vehicle_with_legacy_pivot_json());
    auto jsin = JsonIn(json);
    auto veh = vehicle();

    REQUIRE(jsin.read(veh, true));
    CHECK(veh.mount_to_abs(tripoint_mnt_veh(-1, 0, 0)) == tripoint_abs_ms(5, 6, 0));
    CHECK(veh.mount_to_abs(tripoint_mnt_veh(0, 0, 0)) == tripoint_abs_ms(4, 6, 0));
}

TEST_CASE("vehicle deserialize keeps valid saved parts after an invalid part", "[vehicle][save]") {
    auto json = std::istringstream(vehicle_with_invalid_part_and_legacy_pivot_json());
    auto jsin = JsonIn(json);
    auto veh = vehicle();
    auto loaded = false;

    const auto debug_msg = capture_debugmsg_during([&]() { loaded = jsin.read(veh, true); });

    REQUIRE(loaded);
    CHECK(debug_msg.find("Skipping invalid saved vehicle part") != std::string::npos);
    CHECK(debug_msg.find("missing_saved_vehicle_part") != std::string::npos);
    CHECK(veh.part_count() == 1);
    CHECK(veh.mount_to_abs(tripoint_mnt_veh(0, 0, 0)) == tripoint_abs_ms(4, 6, 0));
}

/// Checks that detaching a vehicle unboards its passenger, also from a broken seat.
/// Bug case: the player sits on a broken seat in a boat, and the boat sinks.
/// The sink code calls `unboard_all` (working seats only) and then `destroy_vehicle`.
/// Board a bicycle, break its seat or keep it intact, detach the bicycle:
/// the player is not `in_vehicle`.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/3318
TEST_CASE("detaching_vehicle_unboards_passengers") {
    clear_all_state();
    const tripoint_bub_ms test_origin(60, 60, 0);
    const auto vehicle_origin = test_origin;
    avatar& player_character = get_avatar();
    map& here = get_map();
    vehicle* veh_ptr = here.add_vehicle(vproto_id("bicycle"), vehicle_origin, -90_degrees, 0, 0);
    here.board_vehicle(test_origin, &player_character);
    REQUIRE(player_character.in_vehicle);
    if (GENERATE(false, true)) {
        const auto seat = here.veh_at(test_origin).part_with_feature(VPFLAG_BOARDABLE, false);
        REQUIRE(seat);
        veh_ptr->set_hp(seat->part(), 0);
        REQUIRE(seat->part().is_broken());
    }
    here.detach_vehicle(veh_ptr);
    REQUIRE(!player_character.in_vehicle);
}

TEST_CASE("installing_opaque_vehicle_board_updates_cached_line_of_sight", "[vehicle][map_cache]") {
    // map::sees() caches results. After a board is installed at (60,62), (60,60) must not see
    // (60,64). Adding a vehicle marks only the vehicle caches dirty, not the seen cache.
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));

    const auto from = tripoint_bub_ms(60, 60, 0);
    const auto to = tripoint_bub_ms(60, 64, 0);
    here.build_map_cache(0, true);
    REQUIRE(here.sees(from, to, -1));

    auto* veh_ptr =
        here.add_vehicle(vproto_id("none"), tripoint_bub_ms(60, 62, 0), 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE(
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_horizontal"), true) >= 0);
    REQUIRE(veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("clothboard_horizontal"), true)
            >= 0);
    here.add_vehicle_to_cache(veh_ptr);
    here.build_map_cache(0, true);

    CHECK_FALSE(here.sees(from, to, -1));
}

TEST_CASE("detaching_opaque_vehicle_invalidates_transparency_cache", "[vehicle][map_cache]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));

    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto* veh_ptr = here.add_vehicle(vproto_id("none"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE(
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_horizontal"), true) >= 0);
    const auto board =
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("clothboard_horizontal"), true);
    REQUIRE(board >= 0);

    const auto board_pos = veh_ptr->bub_part_location(board);
    here.add_vehicle_to_cache(veh_ptr);
    here.build_map_cache(board_pos.z(), true);
    REQUIRE_FALSE(here.is_transparent(board_pos));

    here.destroy_vehicle(veh_ptr);
    here.build_map_cache(board_pos.z(), true);

    CHECK(here.is_transparent(board_pos));
}

TEST_CASE("breaking_opaque_vehicle_board_updates_cached_line_of_sight", "[vehicle][map_cache]") {
    // map::sees() caches results. After the board at (60,62) breaks, (60,60) must see (60,64).
    // The intact board of another vehicle at (62,62) still blocks (62,60) from (62,64).
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));

    const auto add_boarded = [&](const tripoint_bub_ms& pos) {
        auto* const veh = here.add_vehicle(vproto_id("none"), pos, 0_degrees, 0, 0);
        REQUIRE(veh != nullptr);
        REQUIRE(
            veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_horizontal"), true) >= 0);
        REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("clothboard_horizontal"), true)
                >= 0);
        here.add_vehicle_to_cache(veh);
        return veh;
    };
    const auto from = tripoint_bub_ms(60, 60, 0);
    const auto to = tripoint_bub_ms(60, 64, 0);
    auto* const veh_ptr = add_boarded(tripoint_bub_ms(60, 62, 0));
    const auto board = veh_ptr->part_with_feature(0, VPFLAG_OPAQUE, true);
    REQUIRE(board >= 0);
    add_boarded(tripoint_bub_ms(62, 62, 0));
    here.build_map_cache(0, true);
    REQUIRE_FALSE(here.sees(from, to, -1));
    REQUIRE_FALSE(here.sees(tripoint_bub_ms(62, 60, 0), tripoint_bub_ms(62, 64, 0), -1));

    SECTION("hit by an attack") { veh_ptr->damage(board, 100000, DT_TRUE, true, false); }
    SECTION("hit for exactly its durability") {
        veh_ptr->damage(board, veh_ptr->part_info(board).durability, DT_TRUE, true, false);
    }
    // A monster that shoves the vehicle smashes it: 200% damage to more than every part.
    SECTION("smashed") { veh_ptr->smash(here, 2.0f, 2.0f, 1.1f); }
    REQUIRE(veh_ptr->part(board).is_broken());
    here.build_map_cache(0, true);

    CHECK(here.sees(from, to, -1));
    CHECK_FALSE(here.sees(tripoint_bub_ms(62, 60, 0), tripoint_bub_ms(62, 64, 0), -1));
}

TEST_CASE("destroy_grabbed_vehicle_section") {
    clear_all_state();
    GIVEN("A vehicle grabbed by the player") {
        map& here = get_map();
        const tripoint_bub_ms test_origin(60, 60, 0);
        avatar& player_character = get_avatar();
        player_character.setpos(test_origin);
        const auto vehicle_origin = test_origin + tripoint_south_east;
        vehicle* veh_ptr =
            here.add_vehicle(vproto_id("bicycle"), vehicle_origin, -90_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);
        tripoint_bub_ms grab_point = test_origin + tripoint_rel_ms::east();
        player_character.grab(OBJECT_VEHICLE, tripoint_rel_ms::east());
        REQUIRE(player_character.get_grab_type() != OBJECT_NONE);
        REQUIRE(player_character.grab_point == tripoint_rel_ms::east());
        WHEN("The vehicle section grabbed by the player is destroyed") {
            here.destroy(grab_point);
            REQUIRE(veh_ptr->get_parts_at(grab_point, "", part_status_flag::available).empty());
            THEN("The player's grab is released") {
                CHECK(player_character.get_grab_type() == OBJECT_NONE);
                CHECK(player_character.grab_point == tripoint_rel_ms::zero());
            }
        }
    }
}

TEST_CASE("taking_control_of_vehicle_without_engine", "[vehicle]") {
    clear_all_state();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto& player_character = get_avatar();
    player_character.setpos(origin);

    auto* veh_ptr = get_map().add_vehicle(vproto_id("shopping_cart"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE_FALSE(player_character.controlling_vehicle);
    REQUIRE_FALSE(veh_ptr->engine_on);

    veh_ptr->start_engines(true);

    CHECK(player_character.controlling_vehicle);
    CHECK_FALSE(veh_ptr->engine_on);
    CHECK(!player_character.activity);
}

// Regression test for #10906: while a vehicle was remote controlled, game::control_vehicle()
// looked up controls with part index -1 (reading parts[-1]) instead of opening the controls menu.
TEST_CASE("control_vehicle_while_remote_controlling_opens_vehicle_controls", "[vehicle]") {
    clear_all_state();
    auto& here = get_map();
    auto& player_character = get_avatar();
    auto* veh_ptr =
        here.add_vehicle(vproto_id("bubble_car"), tripoint_bub_ms(60, 60, 0), 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    // Spawned vehicles can be locked; a locked vehicle never shows the controls menu.
    veh_ptr->is_locked = false;

    // Stand away from the vehicle, so there is no vehicle part under the player.
    player_character.setpos(tripoint_bub_ms(70, 60, 0));
    REQUIRE_FALSE(here.veh_at(player_character.bub_pos()));

    // Take control the same way the remote drone controller does: activate it, then set the
    // vehicle.
    auto remote = item::spawn(itype_id("remotevehcontrol"));
    remote->activate();
    player_character.i_add(std::move(remote));
    g->setremoteveh(veh_ptr);
    REQUIRE(veh_ptr->player_in_control(player_character));

    // Opening a menu is reported as a debug message in test mode, so this shows that the
    // vehicle controls menu was reached.
    const auto debug_msg = capture_debugmsg_during([&]() { g->control_vehicle(); });
    CHECK_THAT(debug_msg, Catch::Contains("Tried to open UI in test mode"));
    CHECK(g->remoteveh() == veh_ptr);

    g->setremoteveh(nullptr);
    here.destroy_vehicle(veh_ptr);
}

TEST_CASE("moving_flying_vehicle_can_use_wait_menu", "[vehicle][wait]") {
    clear_all_state();
    const auto origin = tripoint_bub_ms(60, 60, 0);

    auto* veh_ptr = get_map().add_vehicle(vproto_id("plane_small"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    veh_ptr->velocity = 100;
    CHECK(vehicle_wait::is_wait_blocked_by_movement(*veh_ptr));
    CHECK_FALSE(vehicle_wait::should_offer_flying_wait_durations(*veh_ptr));

    veh_ptr->set_flying(true);
    CHECK_FALSE(vehicle_wait::is_wait_blocked_by_movement(*veh_ptr));
    CHECK(vehicle_wait::should_offer_flying_wait_durations(*veh_ptr));
}

TEST_CASE("vehicle control scale modifies throttle move cost", "[vehicle][speed]") {
    clear_all_state();
    const auto global_scale = override_option("TIME_ACTION_SCALE", "50");
    const auto player_scale = override_option("PLAYER_ACTION_SCALE", "50");
    const auto vehicle_control_scale = override_option("VEHICLE_CONTROL_SCALE", "100");

    auto& you = get_avatar();
    you.set_moves(25);

    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    veh_ptr->cruise_on = false;
    veh_ptr->pldrive(you, tripoint_rel_veh{0, 1, 0});

    CHECK(you.get_moves() == -25);
}

TEST_CASE("vehicle speed control free in cruise mode", "[vehicle][speed]") {
    clear_all_state();

    auto& you = get_avatar();
    you.set_moves(25);

    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    veh_ptr->cruise_on = true;
    veh_ptr->pldrive(you, tripoint_rel_veh{0, 1, 0});

    CHECK(you.get_moves() == 25);
}

/// Checks one autodrive step of a car toward the next OMT east over grass.
/// The step returns ok on open grass. It returns abort when two columns of known bear traps, pits,
/// open air, walls, deep water or tables block the way.
TEST_CASE("can autodrive", "[vehicle][autodrive]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);

    auto& here = get_map();
    auto& you = get_avatar();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    you.setpos(origin);
    you.clear_map_memory();
    you.set_moves(1000);

    auto* veh_ptr =
        here.add_vehicle(vproto_id("car"), origin, 0_degrees, 100, 0, true, false, true);
    REQUIRE(veh_ptr != nullptr);
    here.board_vehicle(origin, &you);
    veh_ptr->start_engines(true, true);
    veh_ptr->engine_on = true;
    REQUIRE(veh_ptr->player_in_control(you));

    const auto current_omt = project_to<coords::omt>(veh_ptr->abs_ms_location());
    const auto memory_origin = project_to<coords::ms>(current_omt);
    // Keep path planning deterministic; the regression check is the dirty live visibility cache.
    using namespace std::views;
    constexpr auto omt_size = coords::map_squares_per(coords::omt);
    for (const auto x : iota(0, omt_size * 2)) {
        for (const auto y : iota(0, omt_size)) {
            you.memorize_tile(memory_origin + tripoint_rel_ms(x, y, 0), "t_grass", 0, 0);
        }
    }
    you.omt_path = {current_omt + tripoint_rel_omt(1, 0, 0)};
    veh_ptr->is_autodriving = true;

    here.invalidate_visibility_caches();
    REQUIRE(here.visibility_caches_dirty());

    // Block every tile of two columns 6 and 7 tiles east of the car, so no route goes around.
    const auto place_wall = [](const auto& place) {
        for (const auto x : {66, 67}) {
            for (const auto y : iota(0, MAPSIZE_Y)) { place(tripoint_bub_ms(x, y, 0)); }
        }
    };

    SECTION("drives over open grass") { CHECK(veh_ptr->do_autodrive(you) == autodrive_result::ok); }
    SECTION("stops before known bear traps") {
        place_wall([&](const auto& p) {
            here.trap_set(p, tr_beartrap);
            you.add_known_trap(p, tr_beartrap.obj());
        });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
    SECTION("stops before pits") {
        place_wall([&](const auto& p) { here.ter_set(p, t_pit); });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
    SECTION("stops before open air") {
        place_wall([&](const auto& p) { here.ter_set(p, t_open_air); });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
    SECTION("stops before walls") {
        place_wall([&](const auto& p) { here.ter_set(p, t_wall); });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
    SECTION("stops before deep water") {
        place_wall([&](const auto& p) { here.ter_set(p, t_water_dp); });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
    SECTION("stops before tables") {
        place_wall([&](const auto& p) { here.furn_set(p, f_table); });
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
}

/// Checks the autodrive cruise speed when the look-ahead area covers the bus itself.
/// The driver cannot see some tiles under the bus because of its opaque walls. Do not treat these
/// tiles as unseen obstacles.
/// Steps: put a bus that faces east at 5 tiles per turn, and give the next overmap tile east as
/// the destination. On the first autodrive step, the bus turns 15 degrees, and the long side of
/// the bus is inside the look-ahead area. Expect a cruise speed above 1 tile per turn.
TEST_CASE("keeps_autodrive_speed_with_unseen_tiles_under_own_vehicle", "[vehicle][autodrive]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);

    auto& here = get_map();
    auto& you = get_avatar();
    you.clear_map_memory();
    auto* veh_ptr = here.add_vehicle(
        vproto_id("bus"), tripoint_bub_ms(60, 60, 0), 0_degrees, 100, 0, true, false, true);
    REQUIRE(veh_ptr != nullptr);
    const auto controls = veh_ptr->get_avail_parts("CONTROLS");
    REQUIRE(controls.begin() != controls.end());
    const auto seat = (*controls.begin()).pos();
    you.setpos(seat);
    here.board_vehicle(seat, &you);
    you.set_moves(1000);
    veh_ptr->start_engines(true, true);
    veh_ptr->engine_on = true;
    REQUIRE(veh_ptr->player_in_control(you));
    constexpr auto tile_speed = static_cast<int>(vehicles::cmps_per_tile);
    veh_ptr->velocity = 5 * tile_speed;

    const auto current_omt = project_to<coords::omt>(veh_ptr->abs_ms_location());
    const auto memory_origin = project_to<coords::ms>(current_omt);
    using namespace std::views;
    constexpr auto omt_size = coords::map_squares_per(coords::omt);
    for (const auto x : iota(-omt_size, omt_size * 2)) {
        for (const auto y : iota(-omt_size, omt_size * 2)) {
            you.memorize_tile(memory_origin + tripoint_rel_ms(x, y, 0), "t_grass", 0, 0);
        }
    }
    you.omt_path = {current_omt + tripoint_rel_omt(1, 0, 0)};
    veh_ptr->is_autodriving = true;

    REQUIRE(veh_ptr->do_autodrive(you) == autodrive_result::ok);
    REQUIRE(veh_ptr->turn_dir != veh_ptr->face.dir());
    CHECK(veh_ptr->cruise_velocity > tile_speed);
}

TEST_CASE("horde_spawns_skip_owned_vehicle_tiles", "[horde][vehicle][monster][!mayfail]") {
    const auto cleanup = on_out_of_scope([] {
        clear_all_state();
        ACTIVE_OVERMAP_BUFFER.clear();
    });

    SECTION("unowned and untracked vehicle tiles remain valid horde spawn locations") {
        const auto fixture = make_horde_vehicle_spawn_fixture(horde_vehicle_spawn_options{});

        get_map().spawn_monsters(true);

        CHECK(vehicle_points_contain_monster(fixture.vehicle_points));
        CHECK(fixture.horde->empty());
    }

    SECTION("tracked but unowned vehicle tiles remain valid horde spawn locations") {
        const auto fixture = make_horde_vehicle_spawn_fixture(
            horde_vehicle_spawn_options{.tracked = true});

        get_map().spawn_monsters(true);

        CHECK(vehicle_points_contain_monster(fixture.vehicle_points));
        CHECK(fixture.horde->empty());
    }

    SECTION("owned but untracked vehicle tiles are excluded from horde spawn locations") {
        const auto fixture = make_horde_vehicle_spawn_fixture(
            horde_vehicle_spawn_options{.owned = true});

        get_map().spawn_monsters(true);

        CHECK_FALSE(vehicle_points_contain_monster(fixture.vehicle_points));
        CHECK_FALSE(fixture.horde->empty());
    }

    SECTION("owned and tracked vehicle tiles are excluded from horde spawn locations") {
        const auto fixture = make_horde_vehicle_spawn_fixture(
            horde_vehicle_spawn_options{.owned = true, .tracked = true});

        get_map().spawn_monsters(true);

        CHECK_FALSE(vehicle_points_contain_monster(fixture.vehicle_points));
        CHECK_FALSE(fixture.horde->empty());
    }
}

TEST_CASE("add_item_to_broken_vehicle_part") {
    clear_all_state();
    const tripoint_bub_ms test_origin(60, 60, 0);
    const auto vehicle_origin = test_origin;
    vehicle* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), vehicle_origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    const tripoint_bub_ms pos = vehicle_origin + tripoint_rel_ms::west();
    auto cargo_parts = veh_ptr->get_parts_at(pos, "CARGO", part_status_flag::any);
    REQUIRE(!cargo_parts.empty());
    vehicle_part* cargo_part = cargo_parts.front();
    REQUIRE(cargo_part != nullptr);
    // Must not be broken yet
    REQUIRE(!cargo_part->is_broken());
    // For some reason (0 - cargo_part->hp()) is just not enough to destroy a part
    REQUIRE(veh_ptr->mod_hp(*cargo_part, -(1 + cargo_part->hp()), DT_BASH));
    // Now it must be broken
    REQUIRE(cargo_part->is_broken());
    // Now part is really broken, adding an item should fail
    detached_ptr<item> itm2 = item::spawn("jeans");
    itm2 = veh_ptr->add_item(*cargo_part, std::move(itm2));
    CHECK(itm2);
}

TEST_CASE("damage_vehicle_oob") {
    clear_all_state();
    const tripoint_bub_ms test_origin(60, 60, 0);
    g->place_player(test_origin);
    const tripoint_bub_ms vehicle_origin(SEEX, 0, 0);
    vehicle* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), vehicle_origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    // Put an item in the vehicle
    const tripoint_bub_ms cargo_pos = vehicle_origin + tripoint_rel_ms::west();
    auto cargo_parts = veh_ptr->get_parts_at(cargo_pos, "CARGO", part_status_flag::any);
    REQUIRE(!cargo_parts.empty());
    vehicle_part* cargo_part = cargo_parts.front();
    REQUIRE(cargo_part != nullptr);
    REQUIRE(!veh_ptr->add_item(*cargo_part, item::spawn("jeans")));

    // Shift the vehicle half off the map
    g->place_player(test_origin + tripoint_east * SEEX);

    // Check the vehicle is still there.
    optional_vpart_position part_pos = get_map().veh_at(tripoint_bub_ms::zero());
    REQUIRE(part_pos);

    // TODO: vehicle is at origin so tripoint_west == bubble pos; use parts_at_relative(
    // point(-1,0), true ) directly
    auto parts =
        veh_ptr->parts_at_relative(veh_ptr->bubble_to_mount(tripoint_bub_ms(tripoint_west)), true);
    REQUIRE(!parts.empty());
    for (int part : parts) {
        // We aren't actually smashing each chosen part in turn here
        // it's picking a random one each time, hence why we smash them all
        veh_ptr->damage(part, 10000);
    }
}

static void check_wreckage(int zlevel) {
    const tripoint_bub_ms test_origin(60, 60, zlevel);
    const auto vehicle_origin = test_origin;

    vehicle* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), vehicle_origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    vehicle* veh_ptr2 = get_map().add_vehicle(
        vproto_id("car"), vehicle_origin + tripoint_north_west, 0_degrees, 0, 0);
    REQUIRE(veh_ptr2 != nullptr);

    INFO(veh_ptr2->name);
    CHECK(veh_ptr2->name == "Wreckage");
}

TEST_CASE("overlapping_vehicles_make_wreck") {
    clear_all_state();
    check_wreckage(0);
    check_wreckage(OVERMAP_HEIGHT);
    check_wreckage(-OVERMAP_DEPTH);
}

static void test_coord_translate(
    units::angle dir, const tripoint_mnt_veh& pivot, const tripoint_mnt_veh& p,
    tripoint_rel_ms& q) {
    tileray tdir(dir);
    tdir.advance(p.x() - pivot.x());
    q.x() = tdir.dx() + tdir.ortho_dx(p.y() - pivot.y());
    q.y() = tdir.dy() + tdir.ortho_dy(p.y() - pivot.y());
}

TEST_CASE("check_vehicle_rotation_against_old", "[.]") {
    clear_all_state();
    const tripoint_bub_ms test_origin(60, 60, 0);
    const auto vehicle_origin = test_origin;
    vehicle* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), vehicle_origin, 0_degrees, 0, 0);
    const tripoint_mnt_veh pivot;

    for (int dir = 0; dir < 24; dir++) {
        for (int x = -5; x <= 5; x++) {
            for (int y = -5; y <= 5; y++) {
                tripoint_mnt_veh p = {x, y, 0};
                point_rel_ms oldRes;
                veh_ptr->coord_translate(15_degrees * dir, pivot, p, oldRes);

                tripoint_rel_ms newRes;
                test_coord_translate(15_degrees * dir, pivot, p, newRes);

                CHECK(oldRes.x() == newRes.x());
                CHECK(oldRes.y() == newRes.y());
            }
        }
    }
}

TEST_CASE("vehicle_rotation_reverse") {
    clear_all_state();
    const tripoint_bub_ms test_origin(60, 60, 0);
    const auto vehicle_origin = test_origin;
    vehicle* veh_ptr = get_map().add_vehicle(vproto_id("bicycle"), vehicle_origin, 0_degrees, 0, 0);
    const tripoint_mnt_veh pivot;

    for (int dir = 0; dir < 24; dir++) {
        for (int x = -5; x <= 5; x++) {
            for (int y = -5; y <= 5; y++) {
                tripoint_mnt_veh p = {x, y, 0};
                point_rel_ms result;
                veh_ptr->coord_translate(15_degrees * dir, pivot, p, result);

                tripoint_mnt_veh reversed;
                veh_ptr->coord_translate_reverse(
                    15_degrees * dir, pivot, tripoint_rel_ms(result, 0), reversed);

                CHECK(reversed.x() == p.x());
                CHECK(reversed.y() == p.y());
            }
        }
    }
}

TEST_CASE("door_lock_removal_rules", "[vehicle]") {
    clear_all_state();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto* veh_ptr = get_map().add_vehicle(vproto_id("cross_split_test"), origin, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    const auto door_mount = tripoint_mnt_veh(1, 0, 0);
    const auto door_idx = veh_ptr->part_with_feature(door_mount, "OPENABLE", true);
    const auto lock_idx = veh_ptr->part_with_feature(door_mount, "DOOR_LOCKING", true);
    REQUIRE(door_idx >= 0);
    REQUIRE(lock_idx >= 0);

    auto& door_part = veh_ptr->part(door_idx);
    auto& lock_part = veh_ptr->part(lock_idx);
    // DOORS CAN SPAWN OPEN
    if (door_part.open) { door_part.open = false; }
    REQUIRE_FALSE(door_part.open);

    lock_part.enabled = true;
    CHECK_FALSE(veh_ptr->can_unmount(lock_idx));
    door_part.open = true;
    CHECK(veh_ptr->can_unmount(lock_idx));
    door_part.open = false;

    REQUIRE(veh_ptr->mod_hp(door_part, -(door_part.hp() + 1), DT_BASH));
    REQUIRE(veh_ptr->mod_hp(lock_part, -(lock_part.hp() + 1), DT_BASH));
    REQUIRE(door_part.is_broken());
    REQUIRE(lock_part.is_broken());

    auto door_reason = std::string{};
    auto lock_reason = std::string{};
    CHECK(veh_ptr->can_unmount(door_idx, door_reason));
    CHECK(veh_ptr->can_unmount(lock_idx, lock_reason));
}

/// Checks that a plow passes over a dirt mound it already made.
/// A plow turns PLOWABLE terrain into t_dirtmound and makes a "Clanggggg!" sound on other terrain.
/// t_dirtmound is not PLOWABLE, so before the fix the player heard a clang on every plowed mound.
/// The test runs vehicle::transform_terrain once on t_dirt, t_dirtmound and t_pavement under an
/// enabled plow and counts the sounds.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5779
TEST_CASE("plows_dirt_mounds_without_clanging", "[vehicle]") {
    clear_map();
    auto& here = get_map();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto* veh = here.add_vehicle(vproto_id("none"), origin, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    const auto plow = veh->install_part(tripoint_mnt_veh::zero(), vpart_id("plow"), true);
    REQUIRE(plow >= 0);
    veh->part(plow).enabled = true;
    veh->velocity = 1000;

    const auto sounds_from_plowing = [&](const char* terrain) {
        here.ter_set(origin, ter_str_id(terrain));
        here.m_sound_cache.sounds_this_turn = 0;
        veh->transform_terrain();
        return here.m_sound_cache.sounds_this_turn;
    };

    CHECK(sounds_from_plowing("t_dirt") == 0);
    CHECK(here.ter(origin) == ter_str_id("t_dirtmound"));
    CHECK(sounds_from_plowing("t_dirtmound") == 0);
    CHECK(here.ter(origin) == ter_str_id("t_dirtmound"));
    CHECK(sounds_from_plowing("t_pavement") == 1);
}

/// Checks one autodrive step of a flying gyrocopter at z=1 toward the next OMT.
/// Every open air tile has a ledge trap that is always visible.
/// Autodrive must not mark these tiles as obstacles for an aircraft, so the step returns ok.
/// Two columns of walls at the same height still make the step return abort.
TEST_CASE("autodrives_flying_vehicle_over_open_air", "[vehicle][autodrive]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);

    auto& here = get_map();
    auto& you = get_avatar();
    const auto origin = tripoint_bub_ms(60, 60, 1);
    you.setpos(origin);
    you.clear_map_memory();
    you.set_moves(1000);

    auto* veh_ptr = here.add_vehicle(
        vproto_id("helicopter_gyro_test"), origin, 0_degrees, 100, 0, true, false, true);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE(here.ter(origin + tripoint_rel_ms(12, 0, 0)) == ter_id("t_open_air"));
    here.board_vehicle(origin, &you);
    veh_ptr->start_engines(true, true);
    veh_ptr->engine_on = true;
    veh_ptr->set_flying(true);
    REQUIRE(veh_ptr->is_aircraft());
    REQUIRE(veh_ptr->player_in_control(you));

    const auto current_omt = project_to<coords::omt>(veh_ptr->abs_ms_location());
    you.omt_path = {current_omt + tripoint_rel_omt(1, 0, 0)};
    veh_ptr->is_autodriving = true;
    here.invalidate_visibility_caches();

    SECTION("flies over open air") { CHECK(veh_ptr->do_autodrive(you) == autodrive_result::ok); }
    SECTION("stops before walls at its height") {
        for (const auto x : {66, 67}) {
            for (const auto y : std::views::iota(0, MAPSIZE_Y)) {
                here.ter_set(tripoint_bub_ms(x, y, 1), t_wall);
            }
        }
        CHECK(veh_ptr->do_autodrive(you) == autodrive_result::abort);
    }
}

namespace {

struct tow_pair {
    vehicle* tower;
    vehicle* towed;
};

auto make_tow_pair(const tripoint_bub_ms& origin, const vproto_id& proto = vproto_id("bicycle"))
    -> tow_pair {
    auto& here = get_map();
    auto* tower = here.add_vehicle(proto, origin, 0_degrees, 100, 0);
    auto* towed = here.add_vehicle(proto, origin + point(-10, 0), 0_degrees, 100, 0);
    REQUIRE(tower != nullptr);
    REQUIRE(towed != nullptr);
    for (vehicle* veh : {tower, towed}) {
        REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("hd_tow_cable"), true) >= 0);
        here.add_vehicle_to_cache(veh);
    }
    return {.tower = tower, .towed = towed};
}

} // namespace

TEST_CASE("invalidating a tow link clears both vehicles", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    REQUIRE(pair.tower->tow_data.get_towed() == pair.towed);
    REQUIRE(pair.towed->tow_data.get_towed_by() == pair.tower);

    pair.towed->tow_data.clear_towing();
    REQUIRE(pair.tower->tow_data.get_towed() == pair.towed);
    REQUIRE(pair.towed->tow_data.get_towed_by() == nullptr);
    pair.tower->skidding = true;

    pair.tower->invalidate_towing(true);
    CHECK(pair.tower->tow_data.get_other_vehicle() == nullptr);
    CHECK(pair.towed->tow_data.get_other_vehicle() == nullptr);
    CHECK(pair.tower->get_tow_part() < 0);
    CHECK(pair.towed->get_tow_part() < 0);
    CHECK_FALSE(pair.tower->skidding);
}

TEST_CASE("saving a towed vehicle whose tower lost its cable does not crash", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    const auto tower_tow_part = pair.tower->get_tow_part();
    REQUIRE(tower_tow_part >= 0);
    const auto tower_cable_part = pair.tower->part_with_feature(tower_tow_part, "TOW_CABLE", true);
    REQUIRE(tower_cable_part >= 0);
    pair.tower->remove_part(tower_cable_part);
    REQUIRE(pair.tower->get_tow_part() < 0);
    REQUIRE(pair.towed->tow_data.get_towed_by() == pair.tower);

    auto out = std::ostringstream();
    {
        auto json = JsonOut(out);
        CHECK_NOTHROW(pair.towed->serialize(json));
    }

    auto in_stream = std::istringstream(out.str());
    auto in = JsonIn(in_stream);
    auto jo = in.get_object();
    jo.allow_omitted_members();
    auto tow_point = tripoint_bub_ms();
    jo.read("other_tow_point", tow_point);
    CHECK(tow_point == tripoint_bub_ms::zero());
}

TEST_CASE("validate_linked_vehicles rebuilds a tow link from the saved point", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    const auto saved_point = pair.tower->bub_part_location(pair.tower->get_tow_part());
    pair.tower->tow_data.clear_towing();
    pair.towed->tow_data.clear_towing();
    pair.towed->tow_data.other_towing_point = saved_point;

    g->validate_linked_vehicles();

    CHECK(pair.tower->tow_data.get_towed() == pair.towed);
    CHECK(pair.towed->tow_data.get_towed_by() == pair.tower);
    CHECK(pair.towed->tow_data.other_towing_point == tripoint_bub_ms::zero());
}

TEST_CASE("clearing a tow link keeps an unrelated link", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    auto& here = get_map();
    auto* third =
        here.add_vehicle(vproto_id("bicycle"), tripoint_bub_ms(80, 60, 0), 0_degrees, 100, 0);
    REQUIRE(third != nullptr);
    REQUIRE(third->install_part(tripoint_mnt_veh::zero(), vpart_id("hd_tow_cable"), true) >= 0);
    here.add_vehicle_to_cache(third);

    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    REQUIRE(third->tow_data.set_towing(third, pair.towed));
    REQUIRE(pair.tower->tow_data.get_towed() == pair.towed);
    REQUIRE(pair.towed->tow_data.get_towed_by() == third);

    pair.tower->tow_data.clear_towing_symmetric(pair.tower);

    CHECK(pair.tower->tow_data.get_other_vehicle() == nullptr);
    CHECK(pair.towed->tow_data.get_towed_by() == third);
    CHECK(third->tow_data.get_towed() == pair.towed);
}

TEST_CASE("towing mass slows acceleration from either end", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0), vproto_id("car"));
    pair.tower->engine_on = true;
    pair.towed->engine_on = true;
    const auto tower_alone = pair.tower->ground_acceleration(true, 0);
    const auto towed_alone = pair.towed->ground_acceleration(true, 0);
    REQUIRE(tower_alone > 0);
    REQUIRE(towed_alone > 0);
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    CHECK(pair.tower->ground_acceleration(true, 0) < tower_alone);
    CHECK(pair.towed->ground_acceleration(true, 0) < towed_alone);
}

namespace {

auto end_mount(vehicle& veh, bool front) -> tripoint_mnt_veh {
    auto result =
        front ? tripoint_mnt_veh(std::numeric_limits<int>::min(), 0, 0)
              : tripoint_mnt_veh(std::numeric_limits<int>::max(), 0, 0);
    for (const vpart_reference& vp : veh.get_all_parts()) {
        if (vp.part().removed) { continue; }
        const auto mnt = vp.mount();
        if (front ? mnt.x() > result.x() : mnt.x() < result.x()) { result = mnt; }
    }
    return result;
}

} // namespace

TEST_CASE("towing steers a rear-hitched vehicle toward alignment", "[vehicle]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    auto& here = get_map();
    g->place_player(tripoint_bub_ms(80, 60, 0));
    set_time(calendar::turn_zero + 12_hours);

    auto* van =
        here.add_vehicle(vproto_id("security_van"), tripoint_bub_ms(40, 60, 0), 0_degrees, 100, 0);
    auto* car =
        here.add_vehicle(vproto_id("electric_car"), tripoint_bub_ms(62, 52, 0), 0_degrees, 100, 0);
    REQUIRE(van != nullptr);
    REQUIRE(car != nullptr);
    REQUIRE(van->install_part(end_mount(*van, true), vpart_id("hd_tow_cable"), true) >= 0);
    REQUIRE(car->install_part(end_mount(*car, false), vpart_id("hd_tow_cable"), true) >= 0);
    here.add_vehicle_to_cache(van);
    here.add_vehicle_to_cache(car);
    REQUIRE(van->tow_data.set_towing(van, car));
    REQUIRE(car->tow_data.tow_direction == TOW_BACK);

    van->velocity = -100;
    van->do_towing_move();

    const auto signed_turn_degrees = [](units::angle turn) {
        const auto degrees = units::to_degrees(turn);
        return degrees > 180.0 ? degrees - 360.0 : degrees;
    };
    CHECK(car->velocity < 0);
    CHECK(signed_turn_degrees(car->turn_dir) < 0.0);
    CHECK(signed_turn_degrees(car->turn_dir) >= -45.0);
}

TEST_CASE("tow outcome does not depend on attach order", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));

    SECTION("tower connected first") {
        REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
        pair.tower->velocity = 100;
        pair.tower->do_towing_move();
        CHECK(pair.towed->velocity > 0);
    }
    SECTION("towed connected first") {
        REQUIRE(pair.towed->tow_data.set_towing(pair.towed, pair.tower));
        pair.tower->velocity = 100;
        pair.tower->do_towing_move();
        CHECK(pair.towed->velocity > 0);
    }
}

TEST_CASE("side-hitched tow drags the follower toward the leader", "[vehicle]") {
    clear_all_state();
    auto& here = get_map();
    auto* tower =
        here.add_vehicle(vproto_id("bicycle"), tripoint_bub_ms(60, 60, 0), 0_degrees, 100, 0);
    auto* towed =
        here.add_vehicle(vproto_id("electric_car"), tripoint_bub_ms(50, 60, 0), 0_degrees, 100, 0);
    REQUIRE(tower != nullptr);
    REQUIRE(towed != nullptr);
    REQUIRE(tower->install_part(tripoint_mnt_veh::zero(), vpart_id("hd_tow_cable"), true) >= 0);
    REQUIRE(towed->install_part(tripoint_mnt_veh::zero(), vpart_id("hd_tow_cable"), true) >= 0);
    here.add_vehicle_to_cache(tower);
    here.add_vehicle_to_cache(towed);
    REQUIRE(tower->tow_data.set_towing(tower, towed));
    REQUIRE(towed->tow_data.tow_direction == TOW_SIDE);

    const auto towed_before = towed->abs_ms_location();
    tower->velocity = 100;
    tower->do_towing_move();

    CHECK(towed->velocity == 0);
    CHECK(towed->skidding);
    CHECK(towed->abs_ms_location() != towed_before);
}

TEST_CASE("linking a tow cable releases the parking brake on both vehicles", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    const auto tower_alone = pair.tower->slowdown(100);
    const auto towed_alone = pair.towed->slowdown(100);
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));
    CHECK(pair.tower->slowdown(100) < tower_alone);
    CHECK(pair.towed->slowdown(100) < towed_alone);
}

TEST_CASE("towing pulls the other vehicle only when the cable is taut", "[vehicle]") {
    clear_all_state();
    const auto pair = make_tow_pair(tripoint_bub_ms(60, 60, 0));
    REQUIRE(pair.tower->tow_data.set_towing(pair.tower, pair.towed));

    SECTION("the tower driving away pulls the towed vehicle") {
        pair.tower->velocity = 100;
        pair.towed->velocity = 0;
        pair.tower->do_towing_move();
        CHECK(pair.towed->velocity > 0);
    }
    SECTION("the towed vehicle reversing away pulls the tower") {
        pair.tower->velocity = 0;
        pair.towed->velocity = -100;
        pair.towed->do_towing_move();
        CHECK(pair.tower->velocity < 0);
    }
    SECTION("no pull when the tower drives toward the towed vehicle") {
        pair.tower->velocity = -100;
        pair.towed->velocity = 0;
        pair.tower->do_towing_move();
        CHECK(pair.towed->velocity == 0);
    }
    SECTION("no pull when the towed vehicle drives toward the tower") {
        pair.tower->velocity = 0;
        pair.towed->velocity = 100;
        pair.towed->do_towing_move();
        CHECK(pair.tower->velocity == 0);
    }
}
