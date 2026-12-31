#include "avatar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "craft_command.h"
#include "debug.h"
#include "filesystem.h"
#include "game.h"
#include "game_constants.h"
#include "json.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map_helpers.h"
#include "monexamine.h"
#include "monster.h"
#include "npc.h"
#include "overmap/overmap.h"
#include "overmap/overmapbuffer.h"
#include "overmap/overmapbuffer_registry.h"
#include "player_activity.h"
#include "recipe.h"
#include "state_helpers.h"
#include "trap.h"
#include "type_id.h"
#include "world.h"
#include "worldfactory.h"

#include <filesystem>
#include <istream>
#include <iterator>
#include <ostream>
#include <regex>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

/// Save on the first step past an edge. Loading must keep the pet in reach and leave
/// the next strip's stored monsters alone until the grid actually moves.
TEST_CASE("loading_at_a_deferred_submap_edge", "[save][load][walking]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& here = get_map();
    const auto start = project_to<coords::omt>(you.abs_pos());
    const auto cleanup = on_out_of_scope([&] {
        clear_creatures();
        g->place_player_overmap(start);
        clear_all_state();
    });
    g->place_player_overmap(tripoint_abs_omt(100, 100, 0));
    const auto edge = tripoint_bub_ms(g_half_mapsize_x + SEEX - 1, g_half_mapsize_y, 0);
    you.setpos(edge);
    const auto origin = here.get_abs_sub();
    you.setpos(edge + tripoint_rel_ms::east());
    REQUIRE(here.get_abs_sub() == origin);
    const auto pos = you.abs_pos();
    const auto outside = monster(mtype_id("mon_dog"), tripoint_bub_ms(g_mapsize_x, edge.y(), 0));
    const auto sm = project_to<coords::sm>(outside.abs_pos());
    const auto bucket = project_remain<coords::om>(sm);
    const auto stored = [&] {
        return ACTIVE_OVERMAP_BUFFER.get(bucket.quotient)
            .monster_map->count(bucket.remainder_tripoint);
    };
    const auto discard = on_out_of_scope([&] { ACTIVE_OVERMAP_BUFFER.discard_monster_map(sm); });
    ACTIVE_OVERMAP_BUFFER.despawn_monster(outside);
    REQUIRE(stored() == 1);
    auto& pet = spawn_test_monster("mon_dog", edge);
    pet.make_pet();
    const auto pet_pos = pet.abs_pos();
    monexamine::play_with(pet);
    REQUIRE(g->save(false));
    REQUIRE(g->load(save_t::from_save_id(you.get_save_id())));
    CHECK(here.get_abs_sub() == origin);
    CHECK(you.abs_pos() == pos);
    CHECK(stored() == 1);
    REQUIRE(you.activity->monsters.size() == 1);
    const auto loaded_pet = you.activity->monsters.front().lock();
    REQUIRE(loaded_pet);
    CHECK(loaded_pet->abs_pos() == pet_pos);
    you.set_moves(100);
    you.activity->moves_left = 1;
    you.activity->do_turn(you);
    CHECK_FALSE(loaded_pet->has_effect(efftype_id("ai_waiting")));

    you.setpos(pos + tripoint_rel_ms::east());
    REQUIRE(here.get_abs_sub() == origin + point_rel_sm(1, 0));
    CHECK(stored() == 0);
    CHECK(g->critter_at<monster>(outside.abs_pos()) != nullptr);
}

TEST_CASE("failed save load blocks saving over the broken save", "[save][load]") {
    clear_all_state();
    g->clear_failed_load_save_block();
    const auto cleanup = on_out_of_scope([]() {
        clear_all_state();
        g->clear_failed_load_save_block();
    });

    const auto fixture_path = fs::path("tests/data/save/broken_load_save/#QnJva2VuU2F2ZQ==.sav");
    const auto world_path = fs::path(g->get_active_world()->info->folder_path());
    const auto save_path = world_path / "#QnJva2VuU2F2ZQ==.sav";
    CHECK(fs::copy_file(fixture_path, save_path, fs::copy_options::overwrite_existing));

    const auto before_load = read_entire_file(save_path.string());
    auto loaded = true;
    const auto debug_message = capture_debugmsg_during([&]() {
        loaded = g->load(save_t::from_save_id("BrokenSave"));
    });

    CHECK_FALSE(loaded);
    CHECK(debug_message.find("Bad save json") != std::string::npos);
    CHECK_FALSE(g->save(false));
    CHECK(read_entire_file(save_path.string()) == before_load);
}

/// Loading a save used to load the map twice. The save sets the reality bubble size before it
/// reads the player position. Changing the size reloads the map around the player, who still
/// stands at the top-left corner of the old map. Then the load reads the position and loads the
/// map around the player again.
///
/// The test unloads a submap that only the first, wasted reload would bring in: one bubble
/// radius up and left of the map corner. After the load, that submap must still be unloaded.
TEST_CASE("loading a save loads the map only around the saved player position", "[save][load]") {
    clear_all_state();
    // Move the player back so later tests do not find omt (100,100) in the reality bubble.
    const auto start_omt = project_to<coords::omt>(get_avatar().abs_pos());
    const auto cleanup = on_out_of_scope([start_omt]() {
        g->place_player_overmap(start_omt);
        clear_all_state();
    });

    const auto player_omt = tripoint_abs_omt(100, 100, 0);
    g->place_player_overmap(player_omt);
    REQUIRE(g->save(false));
    const auto corner = get_map().get_abs_sub();
    const auto wasted_sm =
        tripoint_abs_sm(corner.x() - g_half_mapsize, corner.y() - g_half_mapsize, 0);
    MAPBUFFER.unload_omt(project_to<coords::omt>(wasted_sm), false);
    REQUIRE(MAPBUFFER.lookup_submap_in_memory(wasted_sm) == nullptr);

    REQUIRE(g->load(save_t::from_save_id(get_avatar().get_save_id())));

    CHECK(project_to<coords::omt>(get_avatar().abs_pos()) == player_omt);
    CHECK(MAPBUFFER.lookup_submap_in_memory(wasted_sm) == nullptr);
}

/// "Craft as last time" crashed after save, quit to the main menu and load (#10083).
/// Set a last craft, save, and load. The save does not store the last craft, so the
/// loaded avatar must have no last craft, recipe, batch size or consumed item.
TEST_CASE("clears the last craft when a save loads", "[save][load][crafting]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& you = get_avatar();
    const auto& rum = recipe_id("brew_rum").obj();
    *you.last_craft = craft_command(&rum, 1, false, &you);
    you.lastrecipe = rum.ident();
    you.last_batch = 1;
    you.lastconsumed = itype_id("2x4");
    REQUIRE(g->save(false));

    REQUIRE(g->load(save_t::from_save_id(you.get_save_id())));

    CHECK(you.last_craft->empty());
    CHECK(you.lastrecipe.is_empty());
    CHECK(you.last_batch == 0);
    CHECK(you.lastconsumed == itype_id("null"));
}

TEST_CASE("manual combat mode is serialized in save data", "[save]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    g->manual_combat_mode = true;

    std::ostringstream save_data;
    g->serialize(save_data);

    CHECK(save_data.str().find(R"("manual_combat_mode": true)") != std::string::npos);
}

/// Checks that a save drops known ledges and keeps other known traps.
/// A ledge is always visible, so each known ledge only makes the save file bigger.
/// The NPC knows a ledge at (60, 60, 0) and a bear trap at (61, 60, 0).
/// After a save and a load it must know only the bear trap and still see the ledge.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/3033
TEST_CASE("drops known ledges when a save loads", "[save][trap]") {
    clear_all_state();
    const auto ledge_pos = tripoint_bub_ms(60, 60, 0);
    const auto beartrap_pos = tripoint_bub_ms(61, 60, 0);
    npc saved;
    saved.add_known_trap(ledge_pos, tr_ledge.obj());
    saved.add_known_trap(beartrap_pos, tr_beartrap.obj());
    auto out = std::ostringstream();
    auto jsout = JsonOut(out);
    saved.serialize(jsout);

    auto in = std::istringstream(out.str());
    auto jsin = JsonIn(in);
    npc loaded;
    loaded.deserialize(jsin);

    CHECK_FALSE(loaded.knows_trap(ledge_pos));
    CHECK(loaded.knows_trap(beartrap_pos));
    CHECK(tr_ledge.obj().can_see(ledge_pos, loaded));
}

/// A dimension reset counts a map reroll, so that the dimension generates with other seeds. The
/// reset saves the game before it deletes the dimension data. Resets a dimension with data on disk
/// and expects the reroll count in the saved master file, so that a game that stops without
/// another save keeps it.
TEST_CASE("saves_the_map_reroll_of_a_dimension_reset", "[save][dimension]") {
    clear_all_state();
    const auto dim = std::string("test_saved_reroll");
    auto* const world = g->get_active_world();
    REQUIRE(world != nullptr);
    REQUIRE(world->write_map_omt(dim, tripoint_abs_omt(8, 8, 0), [](std::ostream& out) {
        out << "[]";
    }));
    const auto rerolls = g->get_map_rerolls();
    REQUIRE(g->reset_dimension(dimension_id(dim)));
    REQUIRE(g->get_map_rerolls() == rerolls + 1);
    auto master = std::string{};
    REQUIRE(world->read_from_file(SAVE_MASTER, [&](std::istream& in) {
        master.assign(std::istreambuf_iterator<char>(in), {});
    }));
    auto saved = std::smatch{};
    REQUIRE(std::regex_search(master, saved, std::regex(R"re("map_rerolls": *(\d+))re")));
    CHECK(std::stoi(saved[1]) == rerolls + 1);
}
