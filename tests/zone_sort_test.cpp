#include "avatar.h"
#include "catch/catch.hpp"
#include "clzones.h"
#include "game.h"
#include "item.h"
#include "json.h"
#include "map/map.h"
#include "map_helpers.h"
#include "player_activity.h"
#include "state_helpers.h"
#include "units_angle.h"
#include "utils/string_formatter.h"
#include "vehicle/vehicle.h"
#include "vehicle/vpart_position.h"

#include <sstream>

namespace {

/// Adds a one-tile loot zone of the given type on a floor tile.
auto add_zone(const char* type, const tripoint_bub_ms& where) -> void {
    g->m.ter_set(where, ter_str_id("t_floor"));
    zone_manager::get_manager()
        .add(type, zone_type_id(type), your_fac, false, true, bub_to_abs(where), bub_to_abs(where));
    zone_manager::get_manager().cache_data();
}

/// Runs "Sort out my loot" until the avatar stops.
auto sort_loot() -> void {
    g->u.assign_activity(activity_id("ACT_MOVE_LOOT"));
    for (auto turn = 0; turn < 100 && g->u.activity->id() != activity_id::NULL_ID(); ++turn) {
        g->u.set_moves(100);
        g->u.activity->do_turn(g->u);
    }
}

/// Lists the items on a tile as "id:count " pairs.
auto contents(const tripoint_bub_ms& where) -> std::string {
    auto text = std::string{};
    for (const auto* it : g->m.i_at(where)) {
        text += string_format("%s:%d ", it->typeId().str(), it->count());
    }
    return text;
}

} // namespace

/// Checks that the avatar can sort loot into zones on other z-levels. The avatar sorts 3 apples and
/// 3 rocks from an unsorted pile. Expect the apples in the food zone upstairs and the rocks in the
/// dump zone on the avatar's level.
TEST_CASE("zone_sort_moves_items_to_loot_zones_on_other_levels", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto food = g->u.bub_pos() + tripoint(-1, 0, 1);
    const auto dump = g->u.bub_pos() + point_north;
    add_zone("LOOT_UNSORTED", unsorted);
    add_zone("LOOT_FOOD", food);
    add_zone("LOOT_DUMP", dump);
    for (const auto* id : {"apple", "rock"}) {
        g->m.add_item(unsorted, item::spawn(itype_id(id), calendar::turn, 3));
    }

    sort_loot();

    CHECK(contents(unsorted).empty());
    CHECK(contents(food) == "apple:3 ");
    CHECK(contents(dump) == "rock:3 ");
}

/// Checks that the avatar sorts loot into the nearest level when several levels have the same zone
/// type. Make the upstairs food zone first, to show that zone order does not decide the level.
/// The avatar sorts 3 apples. Expect all of them in the food zone on the avatar's level.
TEST_CASE("zone_sort_prefers_loot_zones_on_the_nearest_level", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto food_upstairs = g->u.bub_pos() + tripoint(-1, 0, 1);
    const auto food_here = g->u.bub_pos() + point_north;
    add_zone("LOOT_UNSORTED", unsorted);
    add_zone("LOOT_FOOD", food_upstairs);
    add_zone("LOOT_FOOD", food_here);
    g->m.add_item(unsorted, item::spawn(itype_id("apple"), calendar::turn, 3));

    sort_loot();

    CHECK(contents(food_here) == "apple:3 ");
    CHECK(contents(food_upstairs).empty());
}

/// Checks that the avatar can sort loot into a vehicle cargo zone on another level. Put a custom
/// zone that accepts apples on the basket of a bicycle upstairs, and register the bicycle on its
/// own level, as map loading does. The avatar sorts 3 apples. Expect all of them in the basket.
TEST_CASE("zone_sort_moves_items_to_vehicle_zones_on_other_levels", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto basket = g->u.bub_pos() + tripoint(-2, 0, 1);
    add_zone("LOOT_UNSORTED", unsorted);
    g->m.ter_set(basket, ter_str_id("t_floor"));
    auto* const bike =
        g->m.add_vehicle(vproto_id("bicycle_test"), basket + point_east, 0_degrees, 0, 0);
    REQUIRE(bike != nullptr);
    const auto cargo = g->m.veh_at(basket).part_with_feature("CARGO", false);
    REQUIRE(cargo.has_value());
    auto options = zone_options::create(zone_type_id("LOOT_CUSTOM"));
    auto mark = std::istringstream(R"({ "mark": "apple" })");
    options->deserialize(JsonIn(mark).get_object());
    auto zone = zone_data(
        "apples", zone_type_id("LOOT_CUSTOM"), your_fac, false, true, bub_to_abs(basket),
        bub_to_abs(basket), options);
    zone.set_is_vehicle(true);
    bike->loot_zones.emplace(cargo->mount(), zone);
    bike->zones_dirty = false;
    g->m.register_vehicle_zone(bike, basket.z());
    zone_manager::get_manager().cache_vzones();
    g->m.add_item(unsorted, item::spawn(itype_id("apple"), calendar::turn, 3));

    sort_loot();

    CHECK(contents(unsorted).empty());
    CHECK(bike->get_items(cargo->part_index()).size() == 1);
}
