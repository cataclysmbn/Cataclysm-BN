#include "avatar.h"
#include "cata_utility.h"
#include "catalua/catalua_coord.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "character_id.h"
#include "coordinates.h"
#include "game.h"
#include "init.h"
#include "json.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/mapdata.h"
#include "map/submap.h"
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
#include "utils/string_formatter.h"

#include <algorithm>
#include <sstream>
#include <string>

namespace {

auto has_zone(const submap& sm, const std::string& id, const point_sm_ms& p) -> bool {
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
        const auto inside = trigger_zones::
            contains(id, {.dimension = dimension_id(), .pos = project_combine(omt, p)});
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
        trigger_zones::reset();
        hooks = lua["game"]["hooks"];
        old_enter = hooks["on_character_enter_trigger_zone"];
        old_exit = hooks["on_character_exit_trigger_zone"];
        old_functions = lua["game"]["trigger_zone_functions"];
        hooks["on_character_enter_trigger_zone"] = lua.create_table();
        hooks["on_character_exit_trigger_zone"] = lua.create_table();
        lua["game"]["trigger_zone_functions"] = lua.create_table();

        auto& you = get_avatar();
        // Characters are tracked by id.
        old_id = you.getID();
        if (!old_id.is_valid()) { you.setID(g->assign_npc_id()); }
        you.setpos(tripoint_bub_ms(60, 60, 0));
        origin = you.abs_pos();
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
        trigger_zones::reset();
        clear_all_state();
        get_avatar().setID(old_id, true);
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
    override_option no_autosave{"AUTOSAVE", "false"};
    // Without this, do_turn() resizes the bubble and later tests get a shifted map.
    override_option bubble_size{"REALITY_BUBBLE_SIZE", std::to_string(g_reality_bubble_size)};
    character_id old_id;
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
    const auto part = trigger_zone_part{.id = "zone", .area = {{1, 2}, {7, 4}}};
    auto sm = submap(tripoint_abs_sm::zero(), {});
    sm.add_trigger_zone(part);
    for (const auto p : submap_tiles()) {
        if (part.area.contains(p)) { sm.set_ter(p, marker); }
    }

    sm.rotate(turns);

    CAPTURE(turns);
    for (const auto p : submap_tiles()) {
        CAPTURE(p);
        CHECK(has_zone(sm, "zone", p) == (sm.get_ter(p) == marker));
    }
    CHECK((sm.trigger_zones.front() == part) == (turns % 4 == 0));
}

/// Map rotation also swaps the content of submaps, so zones must move with the swap.
TEST_CASE("trigger_zone_moves_with_submap_swap", "[trigger_zone][submap]") {
    auto first = submap(tripoint_abs_sm::zero(), {});
    auto second = submap(tripoint_abs_sm(1, 0, 0), {});
    first.add_trigger_zone({.id = "zone", .area = {{1, 2}, {7, 4}}});
    submap::swap(first, second);
    CHECK(first.trigger_zones.empty());
    CHECK(has_zone(second, "zone", {1, 2}));
}

/// Zones are saved with the submap. Uniform submaps are not saved at all, so a zone must also clear
/// that flag. Adding the same zone again, as a repeated update mapgen does, must not duplicate it.
TEST_CASE("trigger_zone_is_saved_with_submap", "[trigger_zone][submap][save]") {
    const auto part = trigger_zone_part{.id = "zone", .area = {{1, 2}, {7, 4}}};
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
    trigger_zones::reset();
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
    trigger_zones::reset();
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
        {R"("id": "", "shape": "point", "x": 1, "y": 1)", "needs an id"},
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

/// The callbacks run once when a character enters and leaves a zone, hooks first. Nothing runs for
/// steps inside of a zone, or from one zone into an overlapping one that the character was in.
TEST_CASE("trigger_zone_enter_and_exit", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    test.run("test_data.add('a', 1, 4) test_data.add('b', 3, 4)");

    trigger_zones::update_character(you);
    CHECK(test.calls().empty());
    test.move_to(you, 1);
    CHECK(test.calls() == "hook enter a,enter a,");
    CHECK(test.test_data.get<std::string>("who") == you.get_name());
    CHECK(test.test_data.get<bool>("inside"));
    test.move_to(you, 2);
    CHECK(test.calls().empty());
    test.move_to(you, 3);
    CHECK(test.calls() == "hook enter b,enter b,");
    test.move_to(you, 5);
    CHECK(test.calls() == "hook exit a,exit a,");
    test.move_to(you, 20);
    CHECK(test.calls() == "hook exit b,exit b,");
}

/// The avatar and NPCs are tracked on their own, and the turn loop must do the check. The avatar is
/// only moved by the test, so it is the check at the end of the turn that has to find it.
TEST_CASE("trigger_zone_checked_every_turn", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    auto& guy = spawn_npc(abs_to_bub(test.origin + point_rel_ms(2, 1)), "test_talker");
    test.run("test_data.add('npc', 2, 1) test_data.add('you', 10, 1)");
    trigger_zones::update_all_characters();
    CHECK(test.calls() == "hook enter npc,enter npc,");
    CHECK(test.test_data.get<std::string>("who") == guy.get_name());

    you.setpos(test.origin + point_rel_ms(10, 0));
    you.moves = -1000;
    guy.moves = -1000;
    REQUIRE_FALSE(g->do_turn());
    CHECK(test.calls() == "hook enter you,enter you,");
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
        {.id = "npc",
         .callback_id = "test_shared",
         .dimension = dimension_id(),
         .pos = test.origin + point_rel_ms(1, -20),
         .width = 40,
         .height = 40}));
    guy.moves = 100;
    get_avatar().moves = -1000;
    REQUIRE_FALSE(g->do_turn());
    CHECK_THAT(test.calls(), Catch::Contains("enter npc,avatar,"));
}

/// Zones that change while a character stands there. A new zone is entered at the next check, and a
/// removed zone is not left.
TEST_CASE("trigger_zone_added_or_removed_around_character", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    trigger_zones::update_character(you);
    test.run("test_data.add('a', 0, 1)");
    CHECK(test.calls().empty());
    trigger_zones::update_character(you);
    CHECK(test.calls() == "hook enter a,enter a,");
    test.run("gapi.remove_trigger_zone('a')");
    trigger_zones::update_character(you);
    CHECK(test.calls().empty());
}

/// Callbacks can change what they are called for. Teleporting must not run callbacks recursively,
/// and removing a zone must cancel its pending callback.
TEST_CASE("trigger_zone_callbacks_can_change_the_world", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();

    SECTION("teleport out of the zone") {
        test.run("test_data.add('a', 1, 1)");
        test.test_data["on_enter"] = [&]() { you.setpos(test.origin); };
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter a,enter a,");
        trigger_zones::update_character(you);
        CHECK(test.calls() == "hook exit a,exit a,");
    }
    SECTION("remove another zone that is about to be entered") {
        test.run(R"(test_data.add('a', 1, 1) test_data.add('b', 1, 1)
test_data.on_enter = function() gapi.remove_trigger_zone('b') end)");
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter a,enter a,");
    }
    SECTION("remove the own zone") {
        test.run(R"(test_data.add('a', 1, 1)
test_data.on_enter = function(params) gapi.remove_trigger_zone(params.zone.id) end)");
        test.move_to(you, 1);
        CHECK(test.calls() == "hook enter a,enter a,");
        test.move_to(you, 0);
        CHECK(test.calls().empty());
    }
}

/// Broken callbacks are reported and do not stop the game. A zone without callbacks is fine.
TEST_CASE("trigger_zone_callback_errors", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    test.run("gapi.add_trigger_zone({ id = 'a', shape = 'point', pos = test_data.origin })");
    trigger_zones::update_character(you);
    CHECK(test.calls() == "hook enter a,");
    const auto* const entry =
        GENERATE("5", "{ on_character_exit = 5 }", "{ on_character_exit = error }");
    test.run(string_format("game.trigger_zone_functions['a'] = %s", entry));
    const auto dmsg = capture_debugmsg_during([&]() { test.move_to(you, 5); });
    CHECK_THAT(dmsg, Catch::Contains("Failed to run on_character_exit of trigger zone 'a'"));
    CHECK(test.calls() == "hook exit a,");
}

/// A save must keep the zones from Lua and who is in them, or loading inside of a zone would run
/// its callbacks again. Goes through the file of the world.
TEST_CASE("trigger_zones_survive_save_and_load", "[trigger_zone][lua][save]") {
    auto test = lua_zone_fixture();
    auto& you = get_avatar();
    test.run("test_data.add('a', 1, 4)");
    test.move_to(you, 1);
    CHECK(test.calls() == "hook enter a,enter a,");

    auto& w = *g->get_active_world();
    REQUIRE(trigger_zones::save(w));
    trigger_zones::reset();
    CHECK_FALSE(trigger_zones::exists("a"));
    trigger_zones::load(w);

    REQUIRE(trigger_zones::find("a") != nullptr);
    CHECK(trigger_zones::find("a")->callback_id == "test_shared");
    trigger_zones::update_character(you);
    CHECK(test.calls().empty());
    test.move_to(you, 5);
    CHECK(test.calls() == "hook exit a,exit a,");

    trigger_zones::reset();
    REQUIRE(trigger_zones::save(w));
}

/// Zones belong to the dimension they were added in. The same position in another dimension is not
/// in the zone, and deleting a dimension deletes its zones, as a new one can get the same id.
TEST_CASE("trigger_zone_belongs_to_dimension", "[trigger_zone][lua][dimension]") {
    auto test = lua_zone_fixture();
    const auto dim = dimension_id("trigger_zone_test_dim");
    const auto origin = player_reality_bubble_origin();
    const auto home = get_avatar().abs_pos();
    const auto cleanup = on_out_of_scope([&]() {
        g->travel_to_dimension(dimension_id(), world_type_id(), std::nullopt, origin);
        g->delete_dimension(dim);
    });
    test.run("test_data.add('main', 1, 1)");
    REQUIRE(g->travel_to_dimension(dim, world_type_id("default"), std::nullopt, origin));
    test.run("test_data.add('pocket', 2, 1)");
    CHECK(trigger_zones::find("pocket")->dimension == dim);
    test.move_to(get_avatar(), 1);
    CHECK(test.calls().empty());
    test.move_to(get_avatar(), 2);
    CHECK(test.calls() == "hook enter pocket,enter pocket,");
    get_avatar().setpos(home);

    REQUIRE(g->travel_to_dimension(dimension_id(), world_type_id(), std::nullopt, origin));
    REQUIRE(g->delete_dimension(dim));
    CHECK_FALSE(trigger_zones::exists("pocket"));
    CHECK(trigger_zones::exists("main"));
}

/// Checks the Lua functions on real zones: where they are, how to find them, and that mistakes are
/// errors with a message that names the problem. JSON zones must not be removable.
TEST_CASE("trigger_zone_lua_api", "[trigger_zone][lua]") {
    auto test = lua_zone_fixture();
    const auto check = [&](const std::string& expression) {
        CAPTURE(expression);
        CHECK(test.run("return " + expression).as<bool>());
    };
    test.run("zone = test_data.add('a', 1, 2)");
    test.run("function at(x, y, z) return test_data.origin + TripointRelMs.new(x, y, z) end");

    check("zone.id == 'a' and not zone.is_json and zone:exists()");
    check("zone:contains(at(1, 0, 0)) and zone:contains(at(2, 2, 0))");
    check("zone:contains(gapi.get_avatar():bub_pos() + TripointRelMs.new(1, 0, 0))");
    check("zone:contains(at(0, 0, 0)) == false and zone:contains(at(3, 0, 0)) == false");
    check("zone:contains(at(1, 3, 0)) == false and zone:contains(at(1, 0, 1)) == false");
    check("#gapi.get_trigger_zones_at(at(1, 0, 0)) == 1");
    check("gapi.get_trigger_zones_at(at(1, 0, 0))[1].id == 'a'");
    check("#gapi.get_trigger_zones_at(at(0, 0, 0)) == 0");
    check("gapi.get_trigger_zone('a').id == 'a' and gapi.get_trigger_zone('nothing') == nil");

    check("gapi.get_trigger_zone('test_json_rect').is_json");
    check("gapi.get_trigger_zone('test_json_rect'):contains(at(0, 0, 0)) == false");
    check("gapi.get_trigger_zone('test_json_rect'):contains(at(100000, 0, 0)) == nil");

    CHECK_THAT(
        test.error_of("gapi.remove_trigger_zone('test_json_rect')"),
        Catch::Contains("'test_json_rect' is defined in JSON and cannot be removed from Lua"));
    CHECK_THAT(test.error_of("gapi.remove_trigger_zone('nothing')"),
               Catch::Contains("there is no trigger zone 'nothing'"));
    CHECK_THAT(test.error_of("test_data.add('a', 1, 2)"), Catch::Contains("'a' already exists"));
    CHECK_THAT(test.error_of("test_data.add('test_json_rect', 1, 2)"),
               Catch::Contains("already defined in JSON"));
    CHECK_THAT(test.error_of("test_data.add('', 1, 2)"), Catch::Contains("needs an id"));
    CHECK_THAT(test.error_of("test_data.add('b', 1, 0)"), Catch::Contains("at least 1"));
    CHECK_THAT(test.error_of("test_data.add('b', 1, nil)"), Catch::Contains("'width' must be"));
    CHECK_THAT(test.error_of("gapi.add_trigger_zone({ id = 'b', pos = at(0, 0, 0) })"),
               Catch::Contains("'shape' must be"));
    CHECK_THAT(test.error_of("gapi.add_trigger_zone({ id = 'b', shape = 'point' })"),
               Catch::Contains("expected a TripointAbsMs or TripointBubMs"));
    CHECK_FALSE(trigger_zones::exists("b"));

    test.run("gapi.remove_trigger_zone('a')");
    check("zone:exists() == false and zone:contains(at(1, 0, 0)) == false");
    test.run("zone = nil at = nil");
}
