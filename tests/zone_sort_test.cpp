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

/// Adds stairs up at the given tile and stairs down on the tile above it.
auto add_stairs(const tripoint_bub_ms& bottom) -> void {
    g->m.ter_set(bottom, ter_str_id("t_stairs_up"));
    g->m.ter_set(bottom + tripoint_rel_ms::above(), ter_str_id("t_stairs_down"));
}

/// Puts a dump zone in a room 5 tiles north of the avatar, with walls and one door on the south
/// side, and 3 rocks in an unsorted pile next to the avatar. Returns the dump zone tile.
auto add_dump_room(const char* door) -> tripoint_bub_ms {
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto dump = g->u.bub_pos() + tripoint(0, -5, 0);
    add_zone("LOOT_UNSORTED", unsorted);
    add_zone("LOOT_DUMP", dump);
    for (const auto& wall : g->m.points_in_radius(dump, 2)) {
        if (square_dist(wall, dump) == 2) { g->m.ter_set(wall, ter_str_id("t_wall")); }
    }
    g->m.ter_set(dump + point(0, 2), ter_str_id(door));
    g->m.add_item(unsorted, item::spawn(itype_id("rock"), calendar::turn, 3));
    return dump;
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

/// Checks that the avatar can sort loot into zones on other z-levels. Stairs lead to the food zone
/// upstairs. The avatar sorts 3 apples and 3 rocks from an unsorted pile. Expect the apples in the
/// food zone upstairs and the rocks in the dump zone on the avatar's level.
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
    add_stairs(g->u.bub_pos() + point_south_west);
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
/// Stairs lead upstairs, so the avatar can walk to both zones. The avatar sorts 3 apples. Expect
/// all of them in the food zone on the avatar's level.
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
    add_stairs(g->u.bub_pos() + point_south_west);
    g->m.add_item(unsorted, item::spawn(itype_id("apple"), calendar::turn, 3));

    sort_loot();

    CHECK(contents(food_here) == "apple:3 ");
    CHECK(contents(food_upstairs).empty());
}

/// Checks that the avatar can sort loot into a vehicle cargo zone on another level. Put a custom
/// zone that accepts apples on the basket of a bicycle upstairs, and register the bicycle on its
/// own level, as map loading does. Stairs lead to a tile next to the basket. The avatar sorts 3
/// apples. Expect all of them in the basket.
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
    add_stairs(g->u.bub_pos() + tripoint(-2, 1, 0));
    g->m.add_item(unsorted, item::spawn(itype_id("apple"), calendar::turn, 3));

    sort_loot();

    CHECK(contents(unsorted).empty());
    CHECK(bike->get_items(cargo->part_index()).size() == 1);
}

/// Checks that the avatar leaves loot when it cannot walk to the zone. Put a dump zone inside a
/// ring of walls and a food zone next to the avatar. The avatar sorts 3 apples and 3 rocks. Expect
/// the apples in the food zone, the dump zone empty, and the rocks still in the unsorted pile.
TEST_CASE("zone_sort_leaves_loot_when_the_avatar_cannot_walk_to_the_zone", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto food = g->u.bub_pos() + point_north;
    const auto dump = g->u.bub_pos() + tripoint(0, -4, 0);
    add_zone("LOOT_UNSORTED", unsorted);
    add_zone("LOOT_FOOD", food);
    add_zone("LOOT_DUMP", dump);
    for (const auto& wall : g->m.points_in_radius(dump, 1)) {
        if (wall != dump) { g->m.ter_set(wall, ter_str_id("t_wall")); }
    }
    for (const auto* id : {"apple", "rock"}) {
        g->m.add_item(unsorted, item::spawn(itype_id(id), calendar::turn, 3));
    }

    sort_loot();

    CHECK(contents(food) == "apple:3 ");
    CHECK(contents(dump).empty());
    CHECK(contents(unsorted) == "rock:3 ");
}

/// Checks that the avatar uses the next zone when it cannot walk to the first one. Put a food zone
/// upstairs with no stairs and a dump zone next to the avatar. The avatar sorts 3 apples. Expect
/// the apples in the dump zone and the food zone empty.
TEST_CASE(
    "zone_sort_uses_the_next_zone_when_the_avatar_cannot_walk_to_the_first", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto food = g->u.bub_pos() + tripoint(-1, 0, 1);
    const auto dump = g->u.bub_pos() + point_north;
    add_zone("LOOT_UNSORTED", unsorted);
    add_zone("LOOT_FOOD", food);
    add_zone("LOOT_DUMP", dump);
    g->m.add_item(unsorted, item::spawn(itype_id("apple"), calendar::turn, 3));

    sort_loot();

    CHECK(contents(food).empty());
    CHECK(contents(dump) == "apple:3 ");
    CHECK(contents(unsorted).empty());
}

/// Checks that the avatar can sort loot into a room behind a closed door, because it can open the
/// door. Put a dump zone in a walled room with a closed door. The avatar sorts 3 rocks. Expect the
/// rocks in the dump zone.
TEST_CASE("zone_sort_moves_loot_through_closed_doors", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto dump = add_dump_room("t_door_c");

    sort_loot();

    CHECK(contents(dump) == "rock:3 ");
}

/// Checks that the avatar does not sort loot through a door it can open only from the inside. The
/// test map is outdoors, so the avatar is outside the door. Put a dump zone in a walled room with
/// such a door. The avatar sorts 3 rocks. Expect the dump zone empty.
TEST_CASE("zone_sort_leaves_loot_behind_doors_that_open_from_the_inside", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto dump = add_dump_room("t_door_locked");

    sort_loot();

    CHECK(contents(dump).empty());
}

/// Checks that the avatar sorts loot through a closed door while it grabs furniture. While the
/// avatar grabs an object, it avoids rough terrain when it walks. It does not drag the object to
/// the zone. Put a dump zone in a walled room with a closed door, and make the avatar grab a chair.
/// The avatar sorts 3 rocks. Expect the rocks in the dump zone.
TEST_CASE("zone_sort_moves_loot_through_closed_doors_while_grabbing", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto dump = add_dump_room("t_door_c");
    g->m.furn_set(g->u.bub_pos() + point_west, furn_str_id("f_chair"));
    g->u.grab(OBJECT_FURNITURE, tripoint_rel_ms::west());
    REQUIRE(g->u.get_legacy_pathfinding_settings().avoid_rough_terrain);

    sort_loot();

    CHECK(contents(dump) == "rock:3 ");
}
