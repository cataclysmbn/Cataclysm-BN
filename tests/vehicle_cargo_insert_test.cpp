#include "../src/map/map.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "item.h"
#include "map/cargo_or_ground.h"
#include "map_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"
#include "vehicle/vehicle.h"

namespace {

auto count_rocks(const item_stack& stack) -> int {
    auto n = 0;
    for (const item* it : stack) { n += it->typeId() == itype_id("rock") ? it->count() : 0; }
    return n;
}

} // namespace

/// Puts 400 rocks (100 L) into a vehicle cargo part that holds 75 L.
/// Expects 300 rocks in the cargo part and the other 100 returned to the caller or put on the
/// ground. If vehicle::add_item refuses a part of a charge stack, or vehicle_stack::insert drops
/// the rest, the player loses the rocks.
TEST_CASE("vehicle_cargo_keeps_items_that_do_not_fit", "[vehicle][cargo]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));

    const auto vpos = tripoint_bub_ms(60, 60, 0);
    auto* veh = here.add_vehicle(vproto_id("none"), vpos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    const auto cargo =
        veh->install_part(tripoint_mnt_veh::zero(), vpart_id("test_small_cargo_space"), true);
    REQUIRE(cargo >= 0);
    here.add_vehicle_to_cache(veh);
    const auto pos = veh->bub_part_location(cargo);
    const auto rocks = [] { return item::spawn(itype_id("rock"), calendar::turn, 400); };

    SECTION("add_item stores 300 rocks and returns 100") {
        const auto rest = veh->add_item(cargo, rocks());
        CHECK(count_rocks(veh->get_items(cargo)) == 300);
        REQUIRE(rest);
        CHECK(rest->count() == 100);
    }

    SECTION("vehicle_stack::insert puts 100 rocks on the ground") {
        veh->get_items(cargo).insert(rocks());
        CHECK(count_rocks(veh->get_items(cargo)) == 300);
        CHECK(count_rocks(here.i_at(pos)) == 100);
    }

    SECTION("put_in_cargo_or_ground counts 300 rocks in cargo and 100 on the ground") {
        const auto put = put_in_cargo_or_ground(pos, rocks());
        CHECK(put.in_cargo == 300);
        CHECK(put.on_ground == 100);
        CHECK(count_rocks(here.i_at(pos)) == 100);
    }
}
