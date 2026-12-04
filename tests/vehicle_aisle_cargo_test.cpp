#include "../src/map/map.h"
#include "activity_handlers.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "item.h"
#include "map_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"
#include "vehicle/vehicle.h"

#include <vector>

/// Drop 120 rocks (30 L) on the aisle of a vehicle at z = 2 over open air.
/// The aisle holds 25 L, so 100 rocks go into the aisle.
/// In the air, check that the other 20 rocks are in the cargo part on the adjacent tile.
/// On a floor, check that the other 20 rocks are on the ground at the aisle.
/// Players lost crafted and disassembled items this way in a flying airship.
TEST_CASE("aisle_holds_dropped_items_and_overflows_into_adjacent_cargo", "[vehicle][cargo]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));

    const auto vpos = tripoint_bub_ms(60, 60, 2);
    auto* veh = here.add_vehicle(vproto_id("none"), vpos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    const auto cargo_mount = tripoint_mnt_veh(1, 0, 0);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    const auto aisle = veh->install_part(tripoint_mnt_veh::zero(), vpart_id("test_aisle"), true);
    REQUIRE(veh->install_part(cargo_mount, vpart_id("frame_vertical"), true) >= 0);
    const auto cargo = veh->install_part(cargo_mount, vpart_id("test_small_cargo_space"), true);
    REQUIRE(aisle >= 0);
    REQUIRE(cargo >= 0);
    here.add_vehicle_to_cache(veh);

    const auto where = veh->bub_part_location(aisle);
    const auto drop_rocks = [&] {
        auto items = std::vector<detached_ptr<item>>();
        items.push_back(item::spawn(itype_id("rock"), calendar::turn, 120));
        put_into_vehicle_or_drop(get_avatar(), item_drop_reason::deliberate, items, where);
        here.process_falling();
    };
    const auto count_rocks = [](const auto& stack) {
        auto n = 0;
        for (const item* it : stack) { n += it->typeId() == itype_id("rock") ? it->count() : 0; }
        return n;
    };
    const auto rocks_in = [&](const int part) { return count_rocks(veh->get_items(part)); };

    SECTION("in the air, puts 20 rocks into the adjacent cargo part") {
        here.build_map_cache(vpos.z());
        REQUIRE_FALSE(here.has_floor(where));
        drop_rocks();
        CHECK(rocks_in(aisle) == 100);
        CHECK(rocks_in(cargo) == 20);
        CHECK(here.i_at(where).empty());
    }

    SECTION("on a floor, puts 20 rocks on the ground") {
        here.ter_set(where, ter_id("t_floor"));
        here.build_map_cache(vpos.z());
        REQUIRE(here.has_floor(where));
        drop_rocks();
        CHECK(rocks_in(aisle) == 100);
        CHECK(rocks_in(cargo) == 0);
        CHECK(count_rocks(here.i_at(where)) == 20);
    }
}
