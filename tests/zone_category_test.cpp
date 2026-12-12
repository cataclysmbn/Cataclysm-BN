#include "avatar.h"
#include "catch/catch.hpp"
#include "clzones.h"
#include "item.h"
#include "json.h"
#include "state_helpers.h"

#include <sstream>

/// Saves and reloads a "Loot: Categories" zone with LOOT_FOOD and LOOT_CORPSE selected. Then checks
/// that bread sorts to LOOT_FOOD, a rock finds no zone, and get_zone_at() finds the zone for
/// LOOT_CORPSE (butchery uses that lookup) but not for LOOT_WOOD.
TEST_CASE("treats_category_zone_as_each_selected_type", "[zone]") {
    clear_all_state();
    auto& mgr = zone_manager::get_manager();
    const auto where = get_avatar().abs_pos();

    auto options = zone_options::create(zone_type_id("LOOT_CATEGORIES"));
    auto selection = std::istringstream(R"({ "categories": [ "LOOT_FOOD", "LOOT_CORPSE" ] })");
    auto selection_json = JsonIn(selection);
    options->deserialize(selection_json.get_object());
    mgr.add("storage", zone_type_id("LOOT_CATEGORIES"), faction_id("your_followers"), false, true,
            where, where + tripoint_rel_ms(2, 2, 0), options);

    auto saved = std::ostringstream();
    auto saved_json = JsonOut(saved);
    mgr.serialize(saved_json);
    zone_manager::reset_manager();
    auto loaded = std::istringstream(saved.str());
    auto loaded_json = JsonIn(loaded);
    mgr.deserialize(loaded_json);
    mgr.cache_data();

    CHECK(mgr.get_near_zone_type_for_item(*item::spawn("test_bread_light"), where)
          == zone_type_id("LOOT_FOOD"));
    CHECK(mgr.get_near_zone_type_for_item(*item::spawn("rock"), where) == zone_type_id());
    CHECK(mgr.get_zone_at(where, zone_type_id("LOOT_CORPSE")) != nullptr);
    CHECK(mgr.get_zone_at(where, zone_type_id("LOOT_WOOD")) == nullptr);
}
