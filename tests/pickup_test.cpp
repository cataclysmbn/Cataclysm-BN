#include "../src/map/map.h"
#include "../src/vehicle/vpart_position.h"
#include "catch/catch.hpp"
#include "game/game.h"
#include "item/item.h"
#include "item/item_factory.h"
#include "item/itype.h"
#include "item/pickup.h"
#include "state_helpers.h"
#include "ui/auto_pickup.h"
#include "utils/type_id.h"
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
    const auto center = tripoint_bub_ms{60, 60, 0};
    g->place_player(center);

    for (const tripoint_bub_ms& pos : here.points_in_radius(center, 2)) { here.i_clear(pos); }

    here.add_item_or_charges(center, item::spawn("rock"));
    here.add_item_or_charges(center + tripoint_east, item::spawn("stick"));
    here.add_item_or_charges(center + tripoint_east * 2, item::spawn("jeans"));

    const auto pickup_items = pickup::nearby_items_for_pickup(center);

    CHECK(pickup_items.has_ground_items);
    CHECK(pickup_items.items.size() == 2);
    CHECK(count_pickup_items(pickup_items, itype_id("rock")) == 1);
    CHECK(count_pickup_items(pickup_items, itype_id("stick")) == 1);
    CHECK(count_pickup_items(pickup_items, itype_id("jeans")) == 0);
}

TEST_CASE("nearby pickup finds adjacent vehicle cargo", "[pickup][vehicle]") {
    clear_all_state();

    map& here = get_map();
    const auto center = tripoint_bub_ms{60, 60, 0};
    const auto cart_pos = center + tripoint_east;
    g->place_player(center);

    auto* const cart = here.add_vehicle(vproto_id("shopping_cart"), cart_pos, 0_degrees, 0, 0);
    REQUIRE(cart != nullptr);

    const std::optional<vpart_reference> cargo =
        here.veh_at(cart_pos).part_with_feature("CARGO", true);
    REQUIRE(cargo);
    cargo->vehicle().get_items(cargo->part_index()).clear();
    REQUIRE_FALSE(cargo->vehicle().add_item(cargo->part(), item::spawn("jeans")));

    const auto pickup_items = pickup::nearby_items_for_pickup(center);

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
