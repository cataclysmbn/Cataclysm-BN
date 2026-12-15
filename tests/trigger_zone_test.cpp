#include "avatar.h"
#include "cached_options.h"
#include "cata_utility.h"
#include "catalua/catalua_coord.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "game_constants.h"
#include "init.h"
#include "json.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap.h"
#include "map/submap_load_manager.h"
#include "map/trigger_zones.h"
#include "map_helpers.h"
#include "mapgen/mapgen.h"
#include "mapgen/mapgen_constructor.h"
#include "npc.h"
#include "options_helpers.h"
#include "overmap/overmapbuffer.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "utils/json_source_location.h"
#include "utils/string_formatter.h"

#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

const auto test_a = trigger_zone_id("test_a");

// Map tiles in these tests are at y >= 140, because other tests leave the loaded map near (0, 0) or
// (46, 46), and a tile that is already loaded is not generated again.

auto generate_omt(const tripoint_abs_omt& omt, const std::string& terrain) -> void {
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    ACTIVE_OVERMAP_BUFFER.ter_set(omt, oter_id(terrain));
    mapgen_constructor(MAPBUFFER_REGISTRY.primary()).generate(omt, calendar::turn);
}

auto at(const tripoint_abs_omt& omt, const int x, const int y) -> trigger_zones::position {
    return {.dimension = dimension_id(), .pos = project_to<coords::ms>(omt) + point_rel_ms(x, y)};
}

class lua_zone_fixture {
public:
    sol::state& lua = DynamicDataLoader::get_instance().lua->lua;
    sol::table test_data = lua.create_table();
    tripoint_abs_ms origin;

    lua_zone_fixture() {
        reset();
        get_avatar().setpos(tripoint_bub_ms(60, 60, 0));
        origin = get_avatar().abs_pos();
        test_data["origin"] = cata::detail::lua_coords::to_lua(origin);
        lua["test_data"] = test_data;
        lua.safe_script_file("tests/lua/trigger_zone_test.lua");
    }
    ~lua_zone_fixture() { reset(); }

    auto move_to(const int x) -> void {
        get_avatar().setpos(origin + point_rel_ms(x, 0));
        trigger_zones::update_character(get_avatar());
    }
    /// The calls since the last time.
    auto calls() -> std::string {
        const auto result = test_data.get<std::string>("calls");
        test_data["calls"] = "";
        return result;
    }

private:
    auto reset() -> void {
        clear_all_state();
        get_avatar().occupied_trigger_zones.clear();
        for (auto& [pos, sm] : MAPBUFFER_REGISTRY.primary()) {
            if (sm != nullptr) { sm->trigger_zones.clear(); }
        }
        lua["game"]["hooks"]["on_character_enter_trigger_zone"] = lua.create_table();
        lua["game"]["hooks"]["on_character_exit_trigger_zone"] = lua.create_table();
        lua["game"]["trigger_zone_functions"] = lua.create_table();
        lua["test_data"] = sol::lua_nil;
    }
};

} // namespace

/// Zones must turn with the map. The test map marks the tiles of each zone with a terrain.
TEST_CASE("trigger_zones_rotate_with_mapgen", "[trigger_zone][mapgen]") {
    clear_all_state();
    const auto [suffix, x] = GENERATE(
        table<std::string, int>({{"north", 40}, {"east", 42}, {"south", 44}, {"west", 46}}));
    CAPTURE(suffix);
    const auto omt = tripoint_abs_omt(x, 140, 0);
    generate_omt(omt, "test_trigger_zone_" + suffix);

    const auto tm = mapgen_constructor(MAPBUFFER_REGISTRY.primary(), omt);
    const auto check = [&](const std::string& zone, const std::string& marker) {
        CAPTURE(zone);
        auto mismatches = 0;
        auto count = 0;
        for (const auto& p : tm.points_on_zlevel()) {
            const auto inside =
                trigger_zones::contains(trigger_zone_id(zone), at(omt, p.x(), p.y())).value();
            count += inside ? 1 : 0;
            mismatches += inside == (tm.ter(p) == ter_str_id(marker).id()) ? 0 : 1;
        }
        CHECK(mismatches == 0);
        CHECK(count > 0);
    };
    check("test_json_rect", "t_fragile_floor");
    check("test_json_nested", "t_fragile_wall");
}

/// A zone can cross the edge between overmap tiles, and removing it must remove all of it.
TEST_CASE("trigger_zone_spans_overmap_tiles", "[trigger_zone][mapgen]") {
    clear_all_state();
    const auto west = tripoint_abs_omt(54, 144, 0);
    generate_omt(west, "test_trigger_zone_w");
    generate_omt(west + point_east, "test_trigger_zone_e");
    const auto wide = trigger_zone_id("test_json_wide");
    const auto not_touching = at(west, 31, 9);
    REQUIRE(trigger_zones::add({.id = wide, .where = not_touching}));
    REQUIRE(trigger_zones::contains(wide, at(west, 20, 9)) == true);
    REQUIRE(trigger_zones::contains(wide, at(west, 29, 13)) == true);

    REQUIRE(trigger_zones::remove(wide, at(west, 20, 9)));

    CHECK(trigger_zones::contains(wide, at(west, 20, 9)) == false);
    CHECK(trigger_zones::contains(wide, at(west, 29, 13)) == false);
    CHECK(trigger_zones::contains(wide, not_touching) == true);
}

/// A zone outside of a nested mapgen would end up on other tiles after a rotation.
TEST_CASE("trigger_zone_uses_size_of_nested_mapgen", "[trigger_zone][mapgen]") {
    struct nested_mapgen: mapgen_function_json_nested {
        nested_mapgen(): mapgen_function_json_nested(json_source_location{}) {}
        using mapgen_function_json_base::setup_common;
    };
    const auto size = GENERATE(6, 30);
    const auto load = [&](const int x) {
        auto stream = std::istringstream(string_format(
            R"({ "mapgensize": [ %d, %d ], "place_trigger_zones": [
{ "id": "test_a", "shape": "point", "x": %d, "y": 1 } ] })",
            size, size, x));
        auto jsin = JsonIn(stream);
        nested_mapgen().setup_common(jsin.get_object());
    };
    CHECK_NOTHROW(load(size - 1));
    CHECK_THROWS_WITH(load(size), Catch::Contains("outside"));
}

/// The border of the loaded map is dropped without saving, unless a tile is marked as changed.
TEST_CASE("trigger_zone_far_away_is_saved", "[trigger_zone][save]") {
    clear_all_state();
    auto& buffer = MAPBUFFER_REGISTRY.primary();
    // Nothing else is there, and uniform tiles are not saved either.
    const auto omt = tripoint_abs_omt(70, 140, OVERMAP_HEIGHT);
    const auto sm = project_to<coords::sm>(omt);
    const auto where = at(omt, 8, 3);
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    const auto restore_cache = restore_on_out_of_scope<int>(retained_omt_cache_length);
    retained_omt_cache_length = 1;
    // Each border tile of the player lets one more tile stay in memory. Moving applies the option.
    const auto restore_border = restore_on_out_of_scope<bool>(lazy_border_enabled);
    lazy_border_enabled = false;
    auto& you = get_avatar();
    for (const auto step : {SEEX, -SEEX}) {
        you.setpos(you.abs_pos() + point_rel_ms(step, 0));
        g->update_map(you);
    }
    const auto reload = [&]() {
        // Otherwise the border generates these levels, which marks the tile as changed.
        for (auto z = -OVERMAP_DEPTH; z <= OVERMAP_HEIGHT; ++z) {
            buffer.get_submap(
                tripoint_abs_sm(sm.xy(), z), {.mode = mapbuffer_lookup_mode::load_or_generate});
        }
        // Newer border tiles push out the oldest. How many it takes depends on other tests.
        for (auto i = 0; i < 300 && buffer.lookup_submap_in_memory(sm) != nullptr; ++i) {
            const auto begin = sm.xy() + point_rel_sm(2 * i, 0);
            const auto handle = submap_loader.request_load(
                load_request_source::lazy_border, dimension_id(), begin,
                begin + point_rel_sm(2, 2));
            submap_loader.update();
            submap_loader.release_load(handle);
            submap_loader.update();
        }
        REQUIRE(buffer.lookup_submap_in_memory(sm) == nullptr);
        REQUIRE(buffer.lookup_submap(sm) != nullptr);
    };

    // A mapgen function that adds a zone to its own tile would run without end if this generated
    // it.
    CHECK_FALSE(trigger_zones::add({.id = test_a, .where = where}));
    REQUIRE(buffer.get_submap(sm, {.mode = mapbuffer_lookup_mode::load_or_generate}) != nullptr);
    REQUIRE(trigger_zones::add({.id = test_a, .where = where}));
    reload();
    CHECK(trigger_zones::contains(test_a, where) == true);
    REQUIRE(trigger_zones::remove(test_a, where));
    reload();
    CHECK(trigger_zones::contains(test_a, where) == false);
}

/// Hooks run before callbacks, and the turn loop must do the check.
TEST_CASE("trigger_zone_enter_and_exit", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    test.lua.safe_script("test_data.add('test_a', 1, 3) test_data.add('test_b', 3, 2)");

    test.move_to(1);
    CHECK(test.calls() == "hook test_a,enter test_a,");
    test.move_to(2);
    CHECK(test.calls().empty());
    test.move_to(3);
    CHECK(test.calls() == "hook test_b,enter test_b,");
    test.move_to(4);
    CHECK(test.calls() == "hook exit test_a,exit test_a,");

    // Without this, do_turn() resizes the bubble and later tests get a shifted map.
    const auto bubble_size =
        override_option("REALITY_BUBBLE_SIZE", std::to_string(g_reality_bubble_size));
    const auto no_autosave = override_option("AUTOSAVE", "false");
    get_avatar().setpos(test.origin + point_rel_ms(1, 0));
    get_avatar().moves = -1000;
    REQUIRE_FALSE(g->do_turn());
    CHECK(test.calls() == "hook exit test_b,hook test_a,enter test_a,");
}

/// Scripts can remove the zone or the character while the callbacks for it run.
TEST_CASE("trigger_zone_callbacks_can_remove_things", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    test.lua.safe_script("test_data.add('test_a', 1, 1)");

    SECTION("zone in its callback") {
        test.lua.safe_script("test_data.on_enter = test_data.remove");
        test.move_to(1);
        CHECK(test.calls() == "hook test_a,enter test_a,");
        test.move_to(0);
        CHECK(test.calls().empty());
    }
    SECTION("zone in the hook") {
        test.lua.safe_script("test_data.on_hook = test_data.remove");
        test.move_to(1);
        CHECK(test.calls() == "hook test_a,");
    }
    SECTION("NPC") {
        const auto [field, calls] = GENERATE(table<std::string, std::string>(
            {{"on_enter", "hook test_a,enter test_a,"}, {"on_hook", "hook test_a,"}}));
        test.lua.safe_script(
            "test_data.add('test_b', 1, 1) test_data." + field + " = test_data.erase");
        auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(1, 0)), "test_talker");
        const auto keep_alive = g->shared_from(guy);
        trigger_zones::update_character(guy);
        CHECK(test.calls() == calls);
    }
}

/// Lua must get and give zone ids as TriggerZoneId, like the ids of other JSON types.
TEST_CASE("trigger_zone_lua_uses_typed_ids", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    test.lua.safe_script("test_data.add('test_a', 1, 1)");

    const auto result = test.lua.safe_script(R"(
        local id = TriggerZoneId.new("test_a")
        local inside = test_data.origin + TripointRelMs.new(1, 0, 0)
        local zones = gapi.get_trigger_zones_at(inside)
        assert(#zones == 1 and zones[1].id == id)
        assert(id:obj():contains(inside) == true)
        assert(id:obj():contains(test_data.origin) == false)
        local options = { id = "test_a", shape = "point", pos = inside }
        return pcall(gapi.add_trigger_zone, options)
    )");
    CHECK_FALSE(result.get<bool>(0));
    CHECK_THAT(result.get<std::string>(1), Catch::Contains("TriggerZoneId"));
}

/// Otherwise loading a game inside of a zone would run the callbacks again.
TEST_CASE("trigger_zone_occupants_are_saved", "[trigger_zone][save]") {
    auto original = npc();
    original.occupied_trigger_zones = {test_a};
    auto output = std::ostringstream{};
    auto writer = JsonOut(output);
    original.serialize(writer);
    auto input = std::istringstream(output.str());
    auto reader = JsonIn(input);
    auto loaded = npc();
    loaded.deserialize(reader);
    CHECK(loaded.occupied_trigger_zones == std::vector{test_a});
}
