#include "avatar.h"
#include "catch/catch.hpp"
#include "clzones.h"
#include "game.h"
#include "item.h"
#include "map/map.h"
#include "map_helpers.h"
#include "player_activity.h"
#include "state_helpers.h"
#include "utils/string_formatter.h"

/// Sorting moves items to loot zones on other z-levels, and a matching zone upstairs wins over a
/// dump zone on the avatar's level. The avatar sorts 3 apples and 3 rocks from an unsorted pile.
TEST_CASE("zone_sort_moves_items_to_loot_zones_on_other_levels", "[zones][activity]") {
    clear_all_state();
    clear_items(1);
    zone_manager::reset_manager();
    const auto unsorted = g->u.bub_pos() + point_east;
    const auto food = g->u.bub_pos() + tripoint(-1, 0, 1);
    const auto dump = g->u.bub_pos() + point_north;
    for (const auto& [type, where] :
         {std::pair{"LOOT_UNSORTED", unsorted}, {"LOOT_FOOD", food}, {"LOOT_DUMP", dump}}) {
        g->m.ter_set(where, ter_str_id("t_floor"));
        zone_manager::get_manager().add(
            type, zone_type_id(type), your_fac, false, true, bub_to_abs(where), bub_to_abs(where));
    }
    zone_manager::get_manager().cache_data();
    for (const auto* id : {"apple", "rock"}) {
        g->m.add_item(unsorted, item::spawn(itype_id(id), calendar::turn, 3));
    }

    g->u.assign_activity(activity_id("ACT_MOVE_LOOT"));
    for (auto turn = 0; turn < 100 && g->u.activity->id() != activity_id::NULL_ID(); ++turn) {
        g->u.set_moves(100);
        g->u.activity->do_turn(g->u);
    }

    const auto contents = [](const tripoint_bub_ms& where) {
        auto text = std::string{};
        for (const auto* it : g->m.i_at(where)) {
            text += string_format("%s:%d ", it->typeId().str(), it->count());
        }
        return text;
    };
    CHECK(contents(unsorted).empty());
    CHECK(contents(food) == "apple:3 ");
    CHECK(contents(dump) == "rock:3 ");
}
