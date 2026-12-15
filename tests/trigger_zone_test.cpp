#include "avatar.h"
#include "cached_options.h"
#include "cata_utility.h"
#include "catalua/catalua_coord.h"
#include "catalua/catalua_impl.h"
#include "catalua/catalua_mapgen.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "init.h"
#include "json.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/mapdata.h"
#include "map/submap.h"
#include "map/submap_load_manager.h"
#include "map/trigger_zones.h"
#include "map_helpers.h"
#include "mapgen/mapgen.h"
#include "mapgen/mapgen_constructor.h"
#include "mapgen/mapgen_functions.h"
#include "npc.h"
#include "options_helpers.h"
#include "overmap/overmapbuffer.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "utils/json_source_location.h"
#include "utils/string_formatter.h"

#include <algorithm>
#include <memory>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

namespace {

const auto test_a = trigger_zone_id("test_a");
const auto test_b = trigger_zone_id("test_b");

auto has_zone(const submap& sm, const trigger_zone_id& id, const point_sm_ms& p) -> bool {
    return std::ranges::any_of(sm.trigger_zones, [&](const trigger_zone_part& part) {
        return part.id == id && part.area.contains(p);
    });
}

/// Generates the map of an overmap tile after setting its terrain.
auto generate_omt(const tripoint_abs_omt& omt, const std::string& terrain) -> void {
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    ACTIVE_OVERMAP_BUFFER.ter_set(omt, oter_id(terrain));
    auto& buffer = MAPBUFFER_REGISTRY.primary();
    REQUIRE(buffer.lookup_submap_in_memory(project_to<coords::sm>(omt)) == nullptr);
    auto tm = mapgen_constructor(buffer);
    tm.generate(omt, calendar::turn);
}

/// Number of tiles that are in the zone. Every tile must have the marker terrain exactly if it is
/// in the zone, which is only the case if the two were placed and rotated alike.
auto check_zone_matches_terrain(
    const tripoint_abs_omt& omt, const std::string& id, const std::string& terrain) -> int {
    const auto marker = ter_str_id(terrain).id();
    auto tm = mapgen_constructor(MAPBUFFER_REGISTRY.primary(), omt);
    auto count = 0;
    auto mismatches = 0;
    for (const auto& p : tm.points_on_zlevel()) {
        const auto inside = trigger_zones::contains(
            trigger_zone_id(id), {.dimension = dimension_id(), .pos = project_combine(omt, p)});
        REQUIRE(inside.has_value());
        count += *inside ? 1 : 0;
        mismatches += *inside == (tm.ter(p) == marker) ? 0 : 1;
    }
    CAPTURE(id);
    CHECK(mismatches == 0);
    return count;
}

/// Sets up the Lua script of these tests and removes its hooks, callbacks and zones afterwards.
class lua_zone_fixture {
public:
    sol::state& lua = DynamicDataLoader::get_instance().lua->lua;
    sol::table test_data;
    /// The avatar starts here, outside of every zone.
    tripoint_abs_ms origin;

    lua_zone_fixture() {
        clear_all_state();
        hooks = lua["game"]["hooks"];
        old_enter = hooks["on_character_enter_trigger_zone"];
        old_exit = hooks["on_character_exit_trigger_zone"];
        old_functions = lua["game"]["trigger_zone_functions"];
        hooks["on_character_enter_trigger_zone"] = lua.create_table();
        hooks["on_character_exit_trigger_zone"] = lua.create_table();
        lua["game"]["trigger_zone_functions"] = lua.create_table();

        auto& you = get_avatar();
        you.occupied_trigger_zones.clear();
        you.setpos(tripoint_bub_ms(60, 60, 0));
        origin = you.abs_pos();
        clear_zones();
        test_data = lua.create_table();
        test_data["origin"] = cata::detail::lua_coords::to_lua(origin);
        lua["test_data"] = test_data;
        lua.safe_script_file("tests/lua/trigger_zone_test.lua");
    }
    ~lua_zone_fixture() {
        hooks["on_character_enter_trigger_zone"] = old_enter;
        hooks["on_character_exit_trigger_zone"] = old_exit;
        lua["game"]["trigger_zone_functions"] = old_functions;
        lua["test_data"] = sol::lua_nil;
        clear_zones();
        clear_all_state();
        get_avatar().occupied_trigger_zones.clear();
    }

    auto run(const std::string& script) -> sol::object { return lua.safe_script(script); }
    /// The error of a script that must fail.
    auto error_of(const std::string& script) -> std::string {
        const auto result = lua.safe_script(script, sol::script_pass_on_error);
        REQUIRE_FALSE(result.valid());
        return result.get<sol::error>().what();
    }
    /// Moves a character by some tiles to the east of the origin and runs the check.
    auto move_to(Character& who, const int x) -> void {
        who.setpos(origin + point_rel_ms(x, 0));
        trigger_zones::update_character(who);
    }
    /// The calls since the last time.
    auto calls() -> std::string {
        const auto result = test_data.get<std::string>("calls");
        test_data["calls"] = "";
        return result;
    }

private:
    /// clear_all_state() does not know about zones on the map.
    static auto clear_zones() -> void {
        for (auto& [pos, sm] : MAPBUFFER_REGISTRY.primary()) {
            if (sm != nullptr) { sm->trigger_zones.clear(); }
        }
    }

    override_option no_autosave{"AUTOSAVE", "false"};
    // Without this, do_turn() resizes the bubble and later tests get a shifted map.
    override_option bubble_size{"REALITY_BUBBLE_SIZE", std::to_string(g_reality_bubble_size)};
    sol::table hooks;
    sol::object old_enter;
    sol::object old_exit;
    sol::object old_functions;
};

} // namespace

/// A zone part must cover the same tiles as the terrain below it after the submap turned. Marks the
/// tiles with a terrain and compares both. Four quarter turns are the identity.
TEST_CASE("trigger_zone_rotates_with_submap", "[trigger_zone][submap]") {
    const auto turns = GENERATE(0, 1, 2, 3, 4);
    const auto marker = ter_str_id("t_floor").id();
    const auto part = trigger_zone_part{.id = test_a, .area = {{1, 2}, {7, 4}}};
    auto sm = submap(tripoint_abs_sm::zero(), {});
    sm.add_trigger_zone(part);
    for (const auto p : submap_tiles()) {
        if (part.area.contains(p)) { sm.set_ter(p, marker); }
    }

    sm.rotate(turns);

    CAPTURE(turns);
    for (const auto p : submap_tiles()) {
        CAPTURE(p);
        CHECK(has_zone(sm, test_a, p) == (sm.get_ter(p) == marker));
    }
    CHECK((sm.trigger_zones.front() == part) == (turns % 4 == 0));
}

/// Map rotation also swaps the content of submaps, so zones must move with the swap.
TEST_CASE("trigger_zone_moves_with_submap_swap", "[trigger_zone][submap]") {
    auto first = submap(tripoint_abs_sm::zero(), {});
    auto second = submap(tripoint_abs_sm(1, 0, 0), {});
    first.add_trigger_zone({.id = test_a, .area = {{1, 2}, {7, 4}}});
    submap::swap(first, second);
    CHECK(first.trigger_zones.empty());
    CHECK(has_zone(second, test_a, {1, 2}));
}

/// Zones are saved with the submap. Uniform submaps are not saved at all, so a zone must also clear
/// that flag. Adding the same zone again, as a repeated update mapgen does, must not duplicate it.
TEST_CASE("trigger_zone_is_saved_with_submap", "[trigger_zone][submap][save]") {
    const auto part = trigger_zone_part{.id = test_a, .area = {{1, 2}, {7, 4}}};
    auto original = submap(tripoint_abs_sm::zero(), {});
    original.is_uniform = true;
    original.add_trigger_zone(part);
    original.add_trigger_zone(part);
    CHECK_FALSE(original.is_uniform);
    REQUIRE(original.trigger_zones.size() == 1);

    auto output = std::ostringstream{};
    auto writer = JsonOut(output);
    writer.start_object();
    original.store(writer);
    writer.end_object();
    auto input = std::istringstream(output.str());
    auto reader = JsonIn(input);
    const auto data = reader.get_object();
    data.allow_omitted_members();
    auto restored = submap(tripoint_abs_sm::zero(), {});
    restored.load(*data.get_raw("trigger_zones"), "trigger_zones", 0, tripoint_abs_ms::zero(), {});
    REQUIRE(restored.trigger_zones.size() == 1);
    CHECK(restored.trigger_zones.front() == part);
}

/// Zones from mapgen must lie on the terrain they were defined on for each rotation of the overmap
/// tile. Covers normal, nested (with its own rotation) and update mapgen. The test maps mark the
/// tiles of each zone with a terrain.
TEST_CASE("trigger_zones_rotate_with_mapgen", "[trigger_zone][mapgen]") {
    clear_all_state();
    const auto [suffix, x] = GENERATE(
        table<std::string, int>({{"north", 40}, {"east", 42}, {"south", 44}, {"west", 46}}));
    CAPTURE(suffix);
    const auto omt = tripoint_abs_omt(x, 40, 0);
    generate_omt(omt, "test_trigger_zone_" + suffix);

    CHECK(check_zone_matches_terrain(omt, "test_json_rect", "t_fragile_floor") == 48);
    CHECK(check_zone_matches_terrain(omt, "test_json_point", "t_strong_roof") == 1);
    CHECK(check_zone_matches_terrain(omt, "test_json_nested", "t_fragile_wall") == 10);

    REQUIRE(run_mapgen_update_func("test_trigger_zone_update", omt));
    CHECK(check_zone_matches_terrain(omt, "test_json_update", "t_floor") == 10);
    // The update turns the map back and forth.
    CHECK(check_zone_matches_terrain(omt, "test_json_rect", "t_fragile_floor") == 48);
}

/// One mapgen can define several overmap tiles. A zone can cross the edge between them, and each
/// tile gets its part.
TEST_CASE("trigger_zone_spans_overmap_tiles", "[trigger_zone][mapgen]") {
    clear_all_state();
    const auto west = tripoint_abs_omt(50, 40, 0);
    const auto east = west + point_east;
    generate_omt(west, "test_trigger_zone_w");
    generate_omt(east, "test_trigger_zone_e");
    CHECK(check_zone_matches_terrain(west, "test_json_wide", "t_fragile_floor") == 20);
    CHECK(check_zone_matches_terrain(east, "test_json_wide", "t_fragile_floor") == 30);
}

/// Mistakes in the JSON of a zone must be reported when the mapgen is loaded.
TEST_CASE("trigger_zone_json_errors", "[trigger_zone][mapgen]") {
    const auto [zone, message] = GENERATE(table<std::string, std::string>({
        {R"("id": "bad", "shape": "circle", "x": 1, "y": 1)", "must be \"point\" or \"rect\""},
        {R"("id": "bad", "shape": "rect", "x": 1, "y": 1, "width": 0, "height": 1)", "at least 1"},
        {R"("id": "bad", "shape": "rect", "x": 20, "y": 1, "width": 5, "height": 1)", "outside"},
        {R"("id": "bad", "shape": "point", "x": -1, "y": 1)", "outside"},
    }));
    CAPTURE(zone);
    auto stream = std::istringstream(
        string_format(R"({ "place_trigger_zones": [ { %s } ] })", zone));
    auto jsin = JsonIn(stream);
    const auto jo = jsin.get_object();
    jo.allow_omitted_members();
    auto defer = false;
    CHECK_THROWS_WITH(add_mapgen_update_func(jo, defer), Catch::Contains(message));
}

/// A nested mapgen has its own size. A zone that reaches outside of it must be an error, as it
/// would end up on other tiles after a rotation. A large nested mapgen can use all of its tiles.
TEST_CASE("trigger_zone_uses_size_of_nested_mapgen", "[trigger_zone][mapgen]") {
    class nested_mapgen: public mapgen_function_json_nested {
    public:
        nested_mapgen(): mapgen_function_json_nested(json_source_location{}) {}
        auto load(const std::string& json) -> void {
            auto stream = std::istringstream(json);
            auto jsin = JsonIn(stream);
            setup_common(jsin.get_object());
        }
    };
    const auto load = [](const int size, const int x, const int width) {
        nested_mapgen().load(string_format(
            R"({ "mapgensize": [ %d, %d ], "place_trigger_zones": [
{ "id": "test_a", "shape": "rect", "x": %d, "y": 1, "width": %d, "height": 1 } ] })",
            size, size, x, width));
    };
    CHECK_NOTHROW(load(6, 4, 2));
    CHECK_THROWS_WITH(load(6, 4, 3), Catch::Contains("outside"));
    CHECK_NOTHROW(load(30, 20, 10));
    CHECK_THROWS_WITH(load(30, 20, 11), Catch::Contains("outside"));
}

/// A callback without a name or the "lua:" prefix must be reported when the game checks its data.
/// Otherwise the zone would silently do nothing.
TEST_CASE("trigger_zone_type_checks", "[trigger_zone]") {
    CHECK(trigger_zone_id("test_a")->on_character_enter == "lua:TEST_ENTER");
    auto type = trigger_zone_type{};
    type.id = test_a;
    type.on_character_enter = GENERATE("TEST_ENTER", "lua:");
    const auto type_message = capture_debugmsg_during([&]() { type.check(); });
    CHECK_THAT(type_message, Catch::Contains("must have the form"));
}

/// The callbacks run once when a character enters and leaves a zone, hooks first. Nothing runs for
/// steps inside of a zone, or from one zone into an overlapping one that the character was in.
TEST_CASE("trigger_zone_enter_and_exit", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    test.run("test_data.add('test_a', 1, 4) test_data.add('test_b', 3, 4)");

    trigger_zones::update_character(you);
    CHECK(test.calls().empty());
    test.move_to(you, 1);
    CHECK(test.calls() == "hook enter test_a,enter test_a,");
    CHECK(test.test_data.get<std::string>("who") == you.get_name());
    CHECK(test.test_data.get<bool>("inside"));
    test.move_to(you, 2);
    CHECK(test.calls().empty());
    test.move_to(you, 3);
    CHECK(test.calls() == "hook enter test_b,enter test_b,");
    test.move_to(you, 5);
    CHECK(test.calls() == "hook exit test_a,exit test_a,");
    test.move_to(you, 20);
    CHECK(test.calls() == "hook exit test_b,exit test_b,");
}

/// The avatar and NPCs are tracked on their own, and the turn loop must do the check. The avatar is
/// only moved by the test, so it is the check at the end of the turn that has to find it.
TEST_CASE("trigger_zone_checked_every_turn", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(2, 1)), "test_talker");
    test.run("test_data.add('test_a', 2, 1) test_data.add('test_b', 10, 1)");
    trigger_zones::update_all_characters();
    CHECK(test.calls() == "hook enter test_a,enter test_a,");
    CHECK(test.test_data.get<std::string>("who") == guy.get_name());

    you.setpos(test.origin + point_rel_ms(10, 0));
    you.moves = -1000;
    guy.moves = -1000;
    REQUIRE_FALSE(g->do_turn());
    CHECK(test.calls() == "hook enter test_b,enter test_b,");
}

/// NPCs are also checked after each of their own moves, so that they cannot cross a small zone
/// within one turn unnoticed. The avatar resets its stats after the NPCs moved but before the check
/// at the end of the turn, so the order of the calls shows which check found the NPC.
TEST_CASE("trigger_zone_checked_after_npc_move", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    sol::table hooks = test.lua["game"]["hooks"];
    const auto old_hooks = hooks["on_character_reset_stats"].get<sol::object>();
    const auto cleanup = on_out_of_scope([&]() { hooks["on_character_reset_stats"] = old_hooks; });
    hooks["on_character_reset_stats"] = test.lua.create_table();
    test.run(R"(game.add_hook("on_character_reset_stats", function(params)
  if params.character:is_avatar() then test_data.calls = test_data.calls .. "avatar," end
end))");

    auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(5, 0)), "test_talker");
    // Large enough that the NPC stays inside wherever it goes, but without the avatar.
    REQUIRE(trigger_zones::add(
        {.id = test_a,
         .where = {.dimension = dimension_id(), .pos = test.origin + point_rel_ms(1, -20)},
         .width = 40,
         .height = 40}));
    guy.moves = 100;
    get_avatar().moves = -1000;
    REQUIRE_FALSE(g->do_turn());
    CHECK_THAT(test.calls(), Catch::Contains("enter test_a,avatar,"));
}

/// Zones that change while a character stands there. A new zone is entered at the next check, and a
/// removed zone is not left.
TEST_CASE("trigger_zone_added_or_removed_around_character", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    trigger_zones::update_character(you);
    test.run("test_data.add('test_a', 0, 1)");
    CHECK(test.calls().empty());
    trigger_zones::update_character(you);
    CHECK(test.calls() == "hook enter test_a,enter test_a,");
    test.run("gapi.remove_trigger_zone('test_a', test_data.at(0))");
    trigger_zones::update_character(you);
    CHECK(test.calls().empty());
}

/// Callbacks can change what they are called for. Teleporting must not run callbacks recursively,
/// and removing a zone must cancel its pending enter callback.
TEST_CASE("trigger_zone_callbacks_can_change_the_world", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();

    SECTION("teleport out of the zone") {
        test.run("test_data.add('test_a', 1, 1)");
        test.test_data["on_enter"] = [&]() { you.setpos(test.origin); };
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter test_a,enter test_a,");
        trigger_zones::update_character(you);
        CHECK(test.calls() == "hook exit test_a,exit test_a,");
    }
    SECTION("remove another zone that is about to be entered") {
        test.run(R"(test_data.add('test_a', 1, 1) test_data.add('test_b', 1, 1)
test_data.on_enter = function(params) gapi.remove_trigger_zone('test_b', params.pos) end)");
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter test_a,enter test_a,");
    }
    SECTION("remove the zone in a hook, before its own callback") {
        test.run(R"(test_data.add('test_a', 1, 1)
game.add_hook("on_character_enter_trigger_zone", function(params)
  gapi.remove_trigger_zone(params.zone.id, params.pos)
end))");
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter test_a,");
    }
    SECTION("remove the own zone") {
        test.run(R"(test_data.add('test_a', 1, 1)
test_data.on_enter = function(params) gapi.remove_trigger_zone(params.zone.id, params.pos) end)");
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter test_a,enter test_a,");
        test.move_to(you, 0);
        CHECK(test.calls().empty());
    }
}

/// A script can erase an NPC, which does not change its hit points. No callback must get an erased
/// NPC, whether the hook or the callback of an earlier zone erased it.
TEST_CASE("trigger_zone_ignores_erased_npc", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(1, 0)), "test_talker");
    // Keeps the NPC alive for the checks.
    const auto keep = g->shared_from(guy);
    test.run("test_data.add('test_a', 1, 1) test_data.add('test_b', 1, 1)");

    SECTION("by a callback") {
        test.run("test_data.on_enter = function(params) params.char:erase() end");
        trigger_zones::update_character(guy);
        CHECK(test.calls() == "hook enter test_a,enter test_a,");
    }
    SECTION("by a hook") {
        test.run(R"(game.add_hook("on_character_enter_trigger_zone", function(params)
  params.char:erase()
end))");
        trigger_zones::update_character(guy);
        CHECK(test.calls() == "hook enter test_a,");
    }
    REQUIRE(guy.is_dead());
    guy.occupied_trigger_zones.clear();
    trigger_zones::update_character(guy);
    CHECK(test.calls().empty());
}

/// A Lua mapgen function cannot add a zone to the tile it is making: the tile is not stored yet, so
/// loading it would generate it again without end. It must get an error instead.
TEST_CASE("trigger_zone_not_added_during_mapgen", "[trigger_zone][lua][mapgen]") {
    auto test = lua_zone_fixture();
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    const auto omt = tripoint_abs_omt(60, 48, 0);
    ACTIVE_OVERMAP_BUFFER.ter_set(omt, oter_id("test_trigger_zone_north"));
    test.test_data["pos"] = cata::detail::lua_coords::to_lua(project_to<coords::ms>(omt));
    const auto cleanup = on_out_of_scope([&]() {
        test.lua["game"]["mapgen_functions"]["test_trigger_zone"] = sol::lua_nil;
    });
    test.run(R"(game.mapgen_functions["test_trigger_zone"] = function()
  local ok, err = pcall(gapi.add_trigger_zone, { id = "test_a", shape = "point", pos = test_data.pos })
  test_data.ok, test_data.err = ok, tostring(err)
end)");
    MAPBUFFER_REGISTRY.primary().generate_omt(
        omt,
        {.use_selected_mapgen = true,
         .selected_mapgen = std::make_shared<mapgen_function_lua>("test_trigger_zone")});
    REQUIRE(test.test_data["ok"].valid());
    CHECK_FALSE(test.test_data.get<bool>("ok"));
    CHECK_THAT(test.test_data.get<std::string>("err"), Catch::Contains("still being generated"));
    CHECK_FALSE(is_generating_omt(dimension_id(), omt));
}

/// Broken callbacks are reported and do not stop the game. A zone without callbacks is fine.
TEST_CASE("trigger_zone_callback_errors", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    test.run("test_data.add('test_silent', 0, 1) test_data.add('test_a', 5, 1)");
    trigger_zones::update_character(you);
    CHECK(test.calls() == "hook enter test_silent,");
    const auto* const callback = GENERATE("nil", "error");
    test.run(string_format("game.trigger_zone_functions['TEST_ENTER'] = %s", callback));
    const auto dmsg = capture_debugmsg_during([&]() { test.move_to(you, 5); });
    CHECK_THAT(dmsg, Catch::Contains("TEST_ENTER"));
    CHECK(test.calls() == "hook exit test_silent,hook enter test_a,");
}

/// A character must remember its zones in the save, or loading inside of a zone would run the
/// callbacks again.
TEST_CASE("trigger_zone_occupants_are_saved", "[trigger_zone][lua][save]") {
    auto test = lua_zone_fixture();
    auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(1, 0)), "test_talker");
    test.run("test_data.add('test_a', 1, 4)");
    trigger_zones::update_character(guy);
    CHECK(test.calls() == "hook enter test_a,enter test_a,");

    auto output = std::ostringstream{};
    auto writer = JsonOut(output);
    guy.serialize(writer);
    auto input = std::istringstream(output.str());
    auto reader = JsonIn(input);
    auto loaded = npc();
    loaded.deserialize(reader);

    REQUIRE(loaded.occupied_trigger_zones == std::vector{test_a});
    guy.occupied_trigger_zones = loaded.occupied_trigger_zones;
    trigger_zones::update_character(guy);
    CHECK(test.calls().empty());
}

/// Lua can place a zone where the map does not exist yet, and change it later. The tile is then
/// unloaded like the border of the loaded map, which is dropped without saving unless something
/// marked it as changed. Both the new zone and its removal must still be there after loading.
TEST_CASE("trigger_zone_far_away_is_saved", "[trigger_zone][save]") {
    clear_all_state();
    auto& buffer = MAPBUFFER_REGISTRY.primary();
    const auto omt = tripoint_abs_omt(70, 40, 0);
    const auto sm = project_to<coords::sm>(omt);
    const auto where = trigger_zones::position{
        .dimension = dimension_id(), .pos = project_to<coords::ms>(omt) + point_rel_ms(8, 3)};
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    REQUIRE(buffer.lookup_submap_in_memory(sm) == nullptr);
    // Drops tiles soon after they leave the border.
    const auto restore_cache = restore_on_out_of_scope<int>(retained_omt_cache_length);
    retained_omt_cache_length = 1;
    const auto pass_by = [&](const point_abs_omt& border) {
        const auto begin = project_to<coords::sm>(border);
        const auto handle = submap_loader.request_load(
            load_request_source::lazy_border, dimension_id(), begin, begin + point_rel_sm(2, 2));
        submap_loader.update();
        submap_loader.release_load(handle);
        submap_loader.update();
    };
    const auto reload = [&]() {
        pass_by(omt.xy());
        // Newer tiles push out the oldest. How many it takes depends on what other tests left.
        for (auto i = 1; i < 300 && buffer.lookup_submap_in_memory(sm) != nullptr; ++i) {
            pass_by(omt.xy() + point_rel_omt(i, 0));
        }
        REQUIRE(buffer.lookup_submap_in_memory(sm) == nullptr);
        REQUIRE(buffer.lookup_submap(sm) != nullptr);
    };

    // Crosses the edge between two submaps.
    REQUIRE(trigger_zones::add({.id = test_a, .where = where, .width = 8, .height = 2}));
    reload();
    CHECK(trigger_zones::contains(test_a, where) == true);
    REQUIRE(trigger_zones::remove(test_a, where));
    reload();
    CHECK(trigger_zones::contains(test_a, where) == false);
    CHECK(
        trigger_zones::
            contains(test_a, {.dimension = where.dimension, .pos = where.pos + point_rel_ms(7, 0)})
        == false);
}

/// Zones from mapgen are the same as zones from Lua, so they can be removed too. All parts must go,
/// also across overmap tiles, but not a zone with the same id that does not touch it.
TEST_CASE("trigger_zone_from_mapgen_can_be_removed", "[trigger_zone][mapgen]") {
    clear_all_state();
    const auto west = tripoint_abs_omt(54, 44, 0);
    const auto east = west + point_east;
    generate_omt(west, "test_trigger_zone_w");
    generate_omt(east, "test_trigger_zone_e");
    const auto wide = trigger_zone_id("test_json_wide");
    const auto at = [&](const int x, const int y) {
        return trigger_zones::position{
            .dimension = dimension_id(), .pos = project_to<coords::ms>(west) + point_rel_ms(x, y)};
    };
    // One tile of space to the zone from mapgen.
    REQUIRE(trigger_zones::add({.id = wide, .where = at(31, 9)}));
    REQUIRE(trigger_zones::add({.id = test_a, .where = at(21, 10)}));
    REQUIRE(trigger_zones::contains(wide, at(29, 13)) == true);

    REQUIRE(trigger_zones::remove(wide, at(20, 9)));

    for (const auto x : std::views::iota(20, 30)) {
        for (const auto y : std::views::iota(9, 14)) {
            CAPTURE(x, y);
            CHECK(trigger_zones::contains(wide, at(x, y)) == false);
        }
    }
    CHECK(trigger_zones::contains(wide, at(31, 9)) == true);
    CHECK(trigger_zones::contains(test_a, at(21, 10)) == true);
    CHECK_FALSE(trigger_zones::remove(wide, at(20, 9)));
}

/// Zones belong to the map of the dimension they were added in. The same position in another
/// dimension is not in the zone.
TEST_CASE("trigger_zone_belongs_to_dimension", "[trigger_zone][lua][dimension]") {
    auto test = lua_zone_fixture();
    const auto dim = dimension_id("trigger_zone_test_dim");
    const auto origin = player_reality_bubble_origin();
    const auto home = get_avatar().abs_pos();
    const auto cleanup = on_out_of_scope([&]() {
        g->travel_to_dimension(dimension_id(), world_type_id(), std::nullopt, origin);
        g->delete_dimension(dim);
    });
    test.run("test_data.add('test_a', 1, 1)");
    REQUIRE(g->travel_to_dimension(dim, world_type_id("default"), std::nullopt, origin));
    test.run("test_data.add('test_b', 2, 1)");
    test.move_to(get_avatar(), 1);
    CHECK(test.calls().empty());
    test.move_to(get_avatar(), 2);
    CHECK(test.calls() == "hook enter test_b,enter test_b,");
    test.move_to(get_avatar(), 0);
    test.calls();
    get_avatar().setpos(home);

    REQUIRE(g->travel_to_dimension(dimension_id(), world_type_id(), std::nullopt, origin));
    test.move_to(get_avatar(), 2);
    CHECK(test.calls().empty());
    test.move_to(get_avatar(), 1);
    CHECK(test.calls() == "hook enter test_a,enter test_a,");
}

/// Checks the Lua functions on real zones: where they are, how to find them, and that mistakes are
/// errors with a message that names the problem.
TEST_CASE("trigger_zone_lua_api", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    const auto check = [&](const std::string& expression) {
        CAPTURE(expression);
        CHECK(test.run("local at = test_data.at return " + expression).as<bool>());
    };
    test.run("test_data.add('test_a', 1, 2) test_data.zone = gapi.get_trigger_zone('test_a')");

    check("test_data.zone.id == 'test_a'");
    check("test_data.zone:contains(at(1)) and test_data.zone:contains(at(2, 2))");
    check("test_data.zone:contains(gapi.get_avatar():bub_pos() + TripointRelMs.new(1, 0, 0))");
    check("test_data.zone:contains(at(0)) == false and test_data.zone:contains(at(3)) == false");
    check("test_data.zone:contains(at(1, 3)) == false");
    check("test_data.zone:contains(at(1, 0, 1)) == false");
    check("test_data.zone:contains(at(100000)) == nil");
    check("#gapi.get_trigger_zones_at(at(1)) == 1");
    check("gapi.get_trigger_zones_at(at(1))[1].id == 'test_a'");
    check("#gapi.get_trigger_zones_at(at(0)) == 0");
    check("gapi.get_trigger_zone('nothing') == nil");

    CHECK_THAT(test.error_of("gapi.remove_trigger_zone('test_a', test_data.at(0))"),
               Catch::Contains("there is no trigger zone 'test_a' at"));
    CHECK_THAT(test.error_of("test_data.add('nothing', 1, 2)"),
               Catch::Contains("there is no trigger zone type 'nothing'"));
    CHECK_THAT(test.error_of("test_data.add('test_b', 1, 0)"), Catch::Contains("at least 1"));
    CHECK_THAT(test.error_of("test_data.add('test_b', 1, nil)"), Catch::Contains("'width' must be"));
    CHECK_THAT(test.error_of("gapi.add_trigger_zone({ id = 'test_b', pos = test_data.at(0) })"),
               Catch::Contains("'shape' must be"));
    CHECK_THAT(test.error_of("gapi.add_trigger_zone({ id = 'test_b', shape = 'point' })"),
               Catch::Contains("expected a TripointAbsMs or TripointBubMs"));
    CHECK_THAT(
        test.error_of(
            "gapi.add_trigger_zone({ id = 'test_b', shape = 'point', pos = test_data.at(0, 0, 99) })"),
        Catch::Contains("outside of the map"));
    check("gapi.get_trigger_zone('test_b'):contains(at(1)) == false");

    test.run("gapi.remove_trigger_zone('test_a', test_data.at(2, 1))");
    check("test_data.zone:contains(at(1)) == false");
}
