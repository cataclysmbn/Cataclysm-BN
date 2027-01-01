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
#include <string>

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

auto board(vehicle& veh, const std::string& feature = "BOARDABLE") -> void {
    const auto seats = veh.get_avail_parts(feature);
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

/// A player who gets into the vehicle that follows them must not end the follow mode, or the
/// mode would end each time they step on their own cart. The vehicle brakes while the player is
/// on it. The test then moves the player 30 tiles away and the vehicle must accelerate again.
TEST_CASE("vehicle_autopilot_pauses_while_player_rides_the_follower", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    board(follower);
    follower.cruise_velocity = 358;

    follow_one_turn(follower);

    CHECK(follower.is_following);
    CHECK(follower.cruise_velocity == 0);

    auto& you = get_avatar();
    get_map().unboard_vehicle(you.bub_pos());
    REQUIRE_FALSE(you.in_vehicle);
    you.setpos(follower.bub_ms_location() + point(30, 0));

    follow_one_turn(follower);

    CHECK(follower.is_following);
    CHECK(follower.cruise_velocity > 0);
}

/// A player who takes the controls of the vehicle that follows them drives it, so the follow
/// mode must end. The test puts the player at the controls and marks them as the driver.
TEST_CASE("vehicle_autopilot_stops_when_player_drives_the_follower", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    board(follower, "CONTROLS");
    get_avatar().controlling_vehicle = true;
    REQUIRE(follower.player_in_control(get_avatar()));

    follow_one_turn(follower);

    CHECK_FALSE(follower.is_following);
}

/// The autopilot stops for good when a different vehicle is in its path.
/// The vehicle of the player is not such an obstacle, or the follower would stop each time it
/// drives behind the player. The test parks a bus with the player across the path of the car.
TEST_CASE("vehicle_autopilot_does_not_stop_for_the_leader_vehicle", "[vehicle][autopilot]") {
    prepare_follow_test();
    auto& follower = add_follower();
    auto& leader = add_leader({
        .type = vproto_id("schoolbus"),
        .pos = follower_pos + point(10, 0),
        .facing = 90_degrees,
    });
    board(leader);

    follow_one_turn(follower);

    const auto leader_points = leader.get_points();
    REQUIRE(std::ranges::any_of(follower.collision_check_points, [&](const point_abs_ms& p) {
        return leader_points.contains(tripoint_abs_ms(p, leader.abs_ms_location().z()));
    }));
    CHECK(follower.is_following);
}
