#include "../src/map/map.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "map_helpers.h"
#include "monster.h"
#include "mtype.h"
#include "state_helpers.h"
#include "type_id.h"
#include "vehicle/vehicle.h"

TEST_CASE("mps_cmps_round_trip_converges_to_zero", "[vehicle]") {
    constexpr auto max_iterations = 200;

    for (auto v = 1; v <= 50; ++v) {
        auto coll_velocity = v;
        auto iterations = 0;
        while (coll_velocity > 0 && iterations < max_iterations) {
            const auto vel_mps = cmps_to_mps(coll_velocity);
            const auto new_velocity = mps_to_cmps(vel_mps * 0.9);
            coll_velocity = (std::abs(new_velocity) >= std::abs(coll_velocity)) ? 0 : new_velocity;
            ++iterations;
        }
        CAPTURE(v);
        CHECK(coll_velocity == 0);
        CHECK(iterations < max_iterations);
    }
}

TEST_CASE("vehicle_collision_with_wall_terminates", "[vehicle]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));
    clear_vehicles();

    const auto veh_pos = tripoint_bub_ms(60, 60, 0);
    const auto wall_pos = tripoint_bub_ms(60, 59, 0);

    auto* veh_ptr = here.add_vehicle(vproto_id("bicycle_test"), veh_pos, 270_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    REQUIRE(here.ter_set(wall_pos, ter_id("t_concrete_wall")));
    here.build_map_cache(0, true);

    CAPTURE(here.ter(wall_pos).id().str());
    CAPTURE(here.move_cost_ter_furn(wall_pos));
    REQUIRE(here.impassable_ter_furn(wall_pos));

    veh_ptr->velocity = 222;
    const auto probe = veh_ptr->part_collision(vehicle_part_collision_options{
        .part = 0,
        .pos = wall_pos,
        .just_detect = true,
    });
    REQUIRE(probe.type != veh_coll_nothing);

    veh_ptr->velocity = 222;
    const auto ret = veh_ptr->part_collision(vehicle_part_collision_options{
        .part = 0,
        .pos = wall_pos,
    });

    CHECK(ret.type != veh_coll_nothing);
    CHECK(std::abs(veh_ptr->velocity) < 222);
}

TEST_CASE("hallucination_monsters_do_not_shove_vehicles", "[vehicle][monster][hallucination]") {
    clear_all_state();
    move_player_out_of_the_way();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));
    clear_vehicles();

    const auto monster_pos = tripoint_bub_ms(60, 60, 0);
    const auto veh_pos = tripoint_bub_ms(60, 59, 0);
    auto* veh_ptr = here.add_vehicle(vproto_id("bicycle_test"), veh_pos, 270_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    auto& hallucination = spawn_test_monster("mon_zombie_seaweed_brute", monster_pos);
    hallucination.hallucination = true;
    REQUIRE(hallucination.is_hallucination());
    REQUIRE(hallucination.has_flag(MF_PUSH_VEH));

    hallucination.shove_vehicle(veh_pos + tripoint_north, veh_pos);

    CHECK(veh_ptr->velocity == 0);
    CHECK(here.veh_at(veh_pos).has_value());
}

TEST_CASE("vehicle_collision_with_hallucination_terminates", "[vehicle]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));
    clear_vehicles();

    const auto veh_pos = tripoint_bub_ms(60, 60, 0);
    const auto hallucination_pos = tripoint_bub_ms(60, 59, 0);

    auto* veh_ptr = here.add_vehicle(vproto_id("bicycle_test"), veh_pos, 270_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    auto& hallucination = spawn_test_monster("mon_chicken", hallucination_pos);
    hallucination.hallucination = true;
    REQUIRE(g->critter_at<monster>(hallucination_pos, true) == &hallucination);
    const auto target_name = hallucination.disp_name();

    veh_ptr->velocity = 5000;
    const auto ret = veh_ptr->part_collision(vehicle_part_collision_options{
        .part = 0,
        .pos = hallucination_pos,
    });

    CHECK(ret.type == veh_coll_body);
    CHECK(ret.target_name == target_name);
    CHECK(ret.imp == 0);
    CHECK(hallucination.is_dead());
    CHECK(veh_ptr->velocity == 5000);
}

namespace {

struct ram_result {
    int velocity;
    bool skidding;
};

/// Drive a vehicle east from (30, 60) until it stops or hits another vehicle.
auto drive_east(vehicle* veh, const int velocity) -> ram_result {
    auto& here = get_map();
    veh->velocity = velocity;
    for (auto step = 0; step < 20 && veh->velocity != 0; ++step) {
        auto* moved = here.move_vehicle(*veh, tripoint_rel_ms(1, 0, 0), veh->face);
        // move_vehicle returns nullptr after a vehicle collision. The rammer still exists.
        if (moved == nullptr) { break; }
        veh = moved;
    }
    return {.velocity = veh->velocity, .skidding = veh->skidding};
}

auto spawn_eastbound(const char* proto) -> vehicle* {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    clear_vehicles();
    auto* veh =
        get_map().add_vehicle(vproto_id(proto), tripoint_bub_ms(30, 60, 0), 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    return veh;
}

} // namespace

/// A test wall with bash strength 100 in the way of a 6.9 t semi truck and a 1 t car, both at
/// 5 m/s. Breaking the wall costs 25 kJ. The truck carries 86 kJ and drives through. The car
/// carries 13 kJ and stops. At 7.5 m/s the car carries 29 kJ and breaks the wall.
TEST_CASE("heavy_vehicle_breaks_wall_that_stops_light_vehicle", "[vehicle]") {
    const auto wall_pos = tripoint_bub_ms(40, 60, 0);
    const auto ram = [&](const char* proto, const int velocity) {
        auto* veh = spawn_eastbound(proto);
        get_map().ter_set(wall_pos, ter_id("t_wall_ram_test"));
        get_map().build_map_cache(0, true);
        return drive_east(veh, velocity);
    };

    SECTION("semi truck") {
        const auto result = ram("semi_truck_test", 500);
        CHECK(get_map().ter(wall_pos) != ter_id("t_wall_ram_test"));
        CHECK(result.velocity > 0);
    }
    SECTION("car") {
        const auto result = ram("car_test", 500);
        CHECK(get_map().ter(wall_pos) == ter_id("t_wall_ram_test"));
        CHECK(result.velocity == 0);
    }
    SECTION("faster car") {
        ram("car_test", 750);
        CHECK(get_map().ter(wall_pos) != ter_id("t_wall_ram_test"));
    }
}

/// A test door with bash strength 30, or 60 with door blocking furniture next to it, in the way of
/// a 6.9 t semi truck at 5 m/s. The truck carries 86 kJ, enough for strength 185. It breaks the
/// blocked door, which needs 60, and drives on.
TEST_CASE("heavy_vehicle_breaks_blocked_door", "[vehicle]") {
    auto* truck = spawn_eastbound("semi_truck_test");
    const auto door_pos = tripoint_bub_ms(40, 60, 0);
    get_map().ter_set(door_pos, ter_id("t_door_ram_test"));
    get_map().furn_set(tripoint_bub_ms(40, 59, 0), furn_str_id("f_door_block_test"));
    get_map().build_map_cache(0, true);

    const auto result = drive_east(truck, 500);
    CHECK(get_map().ter(door_pos) != ter_id("t_door_ram_test"));
    CHECK(result.velocity > 0);
}

/// A parked car (engine off, brake hold on) that got hit at 15 m/s keeps rolling for a turn.
/// The same car at 5 m/s stops in one turn.
TEST_CASE("parked_car_rolls_after_hard_hit", "[vehicle]") {
    auto* car = spawn_eastbound("car_test");
    REQUIRE(car->brake_hold);
    REQUIRE(!car->engine_on);

    car->velocity = 1500;
    car->gain_moves();
    CHECK(car->velocity > 0);

    car->velocity = 500;
    car->gain_moves();
    CHECK(car->velocity == 0);
}

/// A 6.9 t semi truck at 10 m/s rams the side of a parked car at x 44. The push points a little
/// against the way the car faces, so the car gets a negative speed. In the next turn the car moves
/// on to the east, away from the truck. It does not move back in front of the truck.
TEST_CASE("rammed_car_moves_away_from_rammer", "[vehicle]") {
    auto* truck = spawn_eastbound("semi_truck_test");
    auto* car =
        get_map().add_vehicle(vproto_id("car_test"), tripoint_bub_ms(44, 60, 0), 90_degrees, 0, 0);
    REQUIRE(car != nullptr);
    get_map().build_map_cache(0, true);
    drive_east(truck, 1000);
    REQUIRE(car->velocity < 0);

    get_map().vehmove();
    CHECK(car->bub_ms_location().x() > 44);
}

/// A 6.9 t semi truck at 10 m/s rams a parked 1 t car and keeps its course.
/// A 1 t car at 20 m/s that rams the same parked car skids.
TEST_CASE("only_large_speed_change_makes_rammer_skid", "[vehicle]") {
    const auto ram = [](const char* proto, const int velocity) {
        auto* veh = spawn_eastbound(proto);
        REQUIRE(get_map().add_vehicle(
            vproto_id("car_test"), tripoint_bub_ms(44, 60, 0), 90_degrees, 0, 0));
        get_map().build_map_cache(0, true);
        return drive_east(veh, velocity);
    };

    SECTION("semi truck") { CHECK(!ram("semi_truck_test", 1000).skidding); }
    SECTION("car") { CHECK(ram("car_test", 2000).skidding); }
}
