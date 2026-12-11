#include "../src/map/map.h"
#include "avatar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "map_helpers.h"
#include "state_helpers.h"
#include "travel/travel_destination.h"
#include "vehicle/vehicle.h"

TEST_CASE("travel_destination_accepts_memorized_tiles", "[travel][map_memory]") {
    clear_all_state();

    avatar& you = get_avatar();
    you.clear_map_memory();
    const auto cleanup = on_out_of_scope([&you]() { you.clear_map_memory(); });

    const auto target_abs =
        tripoint_abs_ms(project_to<coords::ms>(get_map().get_abs_sub()), you.abs_pos().z());
    const auto target = abs_to_bub(target_abs);
    REQUIRE_FALSE(you.sees(target));

    you.memorize_symbol(target_abs, '#');

    CHECK(avatar_knows_travel_destination(you, target));
}

TEST_CASE("travel_line_overlay_is_drawn_for_known_targets", "[travel][tiles]") {
    CHECK(should_draw_travel_line_overlay(true, true));
    CHECK_FALSE(should_draw_travel_line_overlay(true, false));
    CHECK(should_draw_travel_line_overlay(false, false));
}

/// Checks "Travel to" a counter while the avatar grabs a shopping cart.
/// Grabbing makes pathfinding avoid rough tiles, and a counter is rough. No route reaches the
/// counter, so the route must end on a tile next to it. The avatar stands 6 tiles west of the
/// counter. The cart is 1 tile west of the avatar.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5450
TEST_CASE("travel_to_counter_while_grabbing_cart_ends_next_to_it", "[travel][grab]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    auto& here = get_map();
    auto& you = get_avatar();
    const auto start = tripoint_bub_ms(60, 60, 0);
    you.setpos(start);
    const auto cart = start + tripoint_rel_ms::west();
    REQUIRE(here.add_vehicle(vproto_id("shopping_cart"), cart, 0_degrees, 0, 0) != nullptr);
    you.grab(OBJECT_VEHICLE, cart - start);
    const auto counter = start + tripoint_rel_ms(6, 0, 0);
    here.furn_set(counter, furn_str_id("f_counter"));
    here.build_map_cache(start.z(), true);

    const auto route = route_next_to(you, counter);

    REQUIRE_FALSE(route.empty());
    CHECK(square_dist(route.back(), counter) == 1);
}
