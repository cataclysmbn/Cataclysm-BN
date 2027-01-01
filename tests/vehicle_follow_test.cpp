#include "../src/map/map.h"
#include "../src/vehicle/vpart_position.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "map_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"
#include "vehicle/vehicle.h"
#include "vehicle/vpart_range.h"

#include <algorithm>

namespace {

const auto follower_pos = tripoint_bub_ms(40, 60, 0);

auto prepare_follow_test() -> void {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    set_time(calendar::turn_zero + 12_hours);
    get_avatar().setpos(follower_pos + point(0, 20));
}

auto add_follower() -> vehicle& {
    auto* const veh = get_map().add_vehicle(vproto_id("car"), follower_pos, 0_degrees, 100, 0);
    REQUIRE(veh != nullptr);
    for (const auto vp : veh->get_all_parts()) { veh->toggle_specific_part(vp.part_index(), true); }
    veh->engine_on = true;
    veh->is_following = true;
    return *veh;
}

struct leader_options {
    vproto_id type;
    tripoint_bub_ms pos;
    units::angle facing = 0_degrees;
};

auto add_leader(const leader_options& opts) -> vehicle& {
    auto* const veh = get_map().add_vehicle(opts.type, opts.pos, opts.facing, 0, 0);
    REQUIRE(veh != nullptr);
    return *veh;
}

auto board(vehicle& veh) -> void {
    const auto seats = veh.get_avail_parts("BOARDABLE");
    REQUIRE(seats.begin() != seats.end());
    const auto seat = *seats.begin();
    auto& you = get_avatar();
    you.setpos(seat.pos());
    get_map().board_vehicle(seat.pos(), &you);
    REQUIRE(you.in_vehicle);
}

auto follow_one_turn(vehicle& follower) -> void {
    follower.drive_to_local_target(get_avatar().abs_pos(), true);
}

} // namespace

/// The follow autopilot stopped when the player was in any vehicle.
/// The test puts the player on a bicycle 30 tiles in front of a car that follows them.
/// After one autopilot turn, the car must continue to follow and must accelerate.
TEST_CASE("vehicle_autopilot_follows_player_in_another_vehicle", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    auto& leader = add_leader({.type = vproto_id("bicycle"), .pos = follower_pos + point(30, 0)});
    board(leader);

    follow_one_turn(follower);

    CHECK(follower.is_following);
    CHECK(follower.cruise_velocity > 0);
}

/// The follow autopilot must stop when the player gets into the vehicle that follows them.
/// If it continued, the vehicle would drive to its own position.
TEST_CASE("vehicle_autopilot_stops_when_player_boards_the_follower", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    board(follower);

    follow_one_turn(follower);

    CHECK_FALSE(follower.is_following);
}

/// The autopilot stops for good when a different vehicle is in its path.
/// The vehicle of the player is not such an obstacle: the follower must brake behind it and
/// continue to follow. The test parks a bus with the player across the path of the car.
TEST_CASE("vehicle_autopilot_brakes_behind_the_leader_vehicle", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    auto& leader = add_leader({
        .type = vproto_id("schoolbus"),
        .pos = follower_pos + point(10, 0),
        .facing = 90_degrees,
    });
    board(leader);
    follower.cruise_velocity = 179;

    follow_one_turn(follower);

    const auto leader_points = leader.get_points();
    REQUIRE(std::ranges::any_of(follower.collision_check_points, [&](const point_abs_ms& p) {
        return leader_points.contains(tripoint_abs_ms(p, leader.abs_ms_location().z()));
    }));
    CHECK(follower.is_following);
    CHECK(follower.cruise_velocity == 0);
}
