#include "../src/map/map.h"
#include "../src/vehicle/vpart_position.h"
#include "activity_actor_definitions.h"
#include "auto_pickup.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "debug.h"
#include "game.h"
#include "item.h"
#include "item_factory.h"
#include "itype.h"
#include "map_helpers.h"
#include "pickup.h"
#include "player_activity.h"
#include "state_helpers.h"
#include "type_id.h"
#include "vehicle/vehicle.h"

#include <algorithm>

static auto count_pickup_items(
    const pickup::nearby_pickup_items& pickup_items, const itype_id& type) -> int {
    return std::ranges::count_if(pickup_items.items, [&type](const item_stack::iterator& iter) {
        return (*iter)->typeId() == type;
    });
}

TEST_CASE("nearby pickup finds items on all adjacent ground tiles", "[pickup]") {
    clear_all_state();

    map& here = get_map();
    g->u.setpos(test_origin);

    for (const tripoint_bub_ms& pos : here.points_in_radius(bub_test_origin(), 2)) {
        here.i_clear(pos);
    }

    here.add_item_or_charges(bub_test_origin(), item::spawn("rock"));
    here.add_item_or_charges(bub_test_origin() + tripoint_east, item::spawn("stick"));
    here.add_item_or_charges(bub_test_origin() + tripoint_east * 2, item::spawn("jeans"));

    const auto pickup_items = pickup::nearby_items_for_pickup(bub_test_origin());

    CHECK(pickup_items.has_ground_items);
    CHECK(pickup_items.items.size() == 2);
    CHECK(count_pickup_items(pickup_items, itype_id("rock")) == 1);
    CHECK(count_pickup_items(pickup_items, itype_id("stick")) == 1);
    CHECK(count_pickup_items(pickup_items, itype_id("jeans")) == 0);
}

TEST_CASE("nearby pickup finds adjacent vehicle cargo", "[pickup][vehicle]") {
    clear_all_state();

    map& here = get_map();
    g->u.setpos(test_origin);
    const auto cart_pos_abs = test_origin + tripoint_rel_ms::east();

    auto* const cart =
        here.add_vehicle(vproto_id("shopping_cart"), abs_to_bub(cart_pos_abs), 0_degrees, 0, 0);
    REQUIRE(cart != nullptr);

    const std::optional<vpart_reference> cargo =
        here.veh_at(abs_to_bub(cart_pos_abs)).part_with_feature("CARGO", true);
    REQUIRE(cargo);
    cargo->vehicle().get_items(cargo->part_index()).clear();
    REQUIRE_FALSE(cargo->vehicle().add_item(cargo->part(), item::spawn("jeans")));

    const auto pickup_items = pickup::nearby_items_for_pickup(bub_test_origin());

    CHECK_FALSE(pickup_items.has_ground_items);
    CHECK(pickup_items.items.size() == 1);
    CHECK(count_pickup_items(pickup_items, itype_id("jeans")) == 1);
}

TEST_CASE("matches_M_filter_only_for_items_made_only_of_material", "[pickup][auto_pickup]") {
    clear_all_state();
    CHECK(
        auto_pickup::autopickup_item_function(*item::spawn_temporary("scrap_copper"), "M:copper"));
    CHECK_FALSE(auto_pickup::autopickup_item_function(*item::spawn_temporary("cable"), "M:copper"));
    for (const auto* type : item_controller->all()) {
        if (!auto_pickup::test_pattern_function(*type, "M:copper")) { continue; }
        CAPTURE(type->get_id().str());
        CHECK_FALSE(type->materials.empty());
    }
}

/// Hauls an apple and a TEST rock one tile east. The apple rots away before the move:
/// it gets relative rot 3.0, one hour passes, and the map processes its items.
/// Expects the rock to arrive with no error message.
/// Before the fix, the rotted apple showed the "Lost target item of ACT_MOVE_ITEMS" error.
TEST_CASE("skips_a_hauled_item_that_is_gone", "[pickup][activity][issue_4733]") {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto pos = you.bub_pos();
    here.add_item(pos, item::spawn("test_rock"));
    here.add_item(pos, item::spawn("apple"));
    auto stack = here.i_at(pos);
    const auto items = std::vector<item*>(stack.begin(), stack.end());
    REQUIRE(items.size() == 2);

    you.assign_activity(
        std::make_unique<player_activity>(std::make_unique<move_items_activity_actor>(
            items, std::vector<int>{0, 0}, false, tripoint_rel_ms(1, 0, 0))));
    items.back()->set_relative_rot(3.0);
    calendar::turn += 1_hours;
    here.process_items();
    REQUIRE(here.i_at(pos).size() == 1);
    you.set_moves(1000);

    CHECK(capture_debugmsg_during([&] { you.activity->do_turn(you); }).empty());
    CHECK(here.i_at(pos).empty());
    CHECK(here.i_at(pos + point_east).size() == 1);
}
