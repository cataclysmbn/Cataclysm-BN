#include "../src/map/map.h"
#include "activity_actor_definitions.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "craft_command.h"
#include "item.h"
#include "map_helpers.h"
#include "player_activity.h"
#include "recipe.h"
#include "requirements.h"
#include "state_helpers.h"
#include "type_id.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

/// Returns a paused craft of `batch` results of the `id` recipe that needs no more components.
auto make_paused_craft(const recipe_id& id, int batch = 1) -> detached_ptr<item> {
    auto craft =
        item::spawn(&id.obj(), batch, std::vector<detached_ptr<item>>{}, std::vector<item_comp>{});
    craft->set_tools_to_continue(true);
    return craft;
}

} // namespace

/// Checks that a paused craft needs its tool qualities to continue. A player could start a craft,
/// pause it, drop the tools and continue the craft without them. The `test_rock_screw_quality`
/// recipe needs SCREW 1. The test continues a paused craft with no tools and expects a refusal,
/// then with `test_screwdriver` and expects success.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10704
TEST_CASE(
    "refuses to continue a paused craft without its tool qualities", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_screw_quality"));

    CHECK_FALSE(you.can_continue_craft(*craft));

    you.i_add(item::spawn("test_screwdriver"));
    you.invalidate_crafting_inventory();
    CHECK(you.can_continue_craft(*craft));
}

/// Checks that a paused craft needs its cached tool and the charges for the next 5% step.
/// A player could pause a craft, lose a tool such as a fire, and continue the craft for a few more
/// percent. A batch of 10 of the `test_rock_battery_tool` recipe uses 10 charges of
/// `test_battery_tool` for each item, so 5 charges for each 5% step. The test caches that tool and
/// expects a refusal with no tool or 4 charges, and success with 5 charges. A craft that paid all
/// of its charges at the start needs the tool but no charges. The test expects success with an
/// empty tool and a refusal with no tool.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5109
TEST_CASE(
    "refuses to continue a paused craft without its cached tool", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_battery_tool"), 10);
    craft->set_cached_tool_selections({comp_selection<
        tool_comp>(usage_from::player, tool_comp(itype_id("test_battery_tool"), 10))});
    const auto give_tool = [&](int charges) {
        auto& tool = you.i_add(item::spawn("test_battery_tool"));
        tool.ammo_set(tool.ammo_default(), charges);
        you.invalidate_crafting_inventory();
    };

    SECTION("without the tool") { CHECK_FALSE(you.can_continue_craft(*craft)); }
    SECTION("with too few charges") {
        give_tool(4);
        CHECK_FALSE(you.can_continue_craft(*craft));
    }
    SECTION("with the charges for the next step") {
        give_tool(5);
        CHECK(you.can_continue_craft(*craft));
    }
    SECTION("fully prepaid with an empty tool") {
        craft->set_var("craft_tools_fully_prepaid", 1);
        give_tool(0);
        CHECK(you.can_continue_craft(*craft));
    }
    SECTION("fully prepaid without the tool") {
        craft->set_var("craft_tools_fully_prepaid", 1);
        CHECK_FALSE(you.can_continue_craft(*craft));
    }
}

/// Checks the tool selection when a player continues a paused craft after moving its charged tool
/// from the inventory to the map. Without a new selection, the game looks for the charges in the
/// inventory at each 5% step, does not find them and stops the craft. The test caches
/// `test_battery_tool` from the inventory and puts the tool with 100 charges next to the avatar. It
/// expects `can_continue_craft` to select the tool from the map and `craft_consume_tools` to use
/// its charges.
TEST_CASE(
    "selects a cached charged tool again after it moved to the map", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_battery_tool"), 10);
    craft->set_cached_tool_selections({comp_selection<
        tool_comp>(usage_from::player, tool_comp(itype_id("test_battery_tool"), 10))});
    auto tool = item::spawn("test_battery_tool");
    tool->ammo_set(tool->ammo_default(), 100);
    auto& dropped = *tool;
    get_map().add_item(you.bub_pos() + point_east, std::move(tool));
    you.invalidate_crafting_inventory();

    REQUIRE(you.can_continue_craft(*craft));
    const auto& tools = craft->get_cached_tool_selections();
    REQUIRE(tools.size() == 1);
    CHECK(tools.front().use_from == usage_from::map);
    CHECK(you.craft_consume_tools(*craft, 1, false));
    CHECK(dropped.ammo_remaining() < 100);
}

/// Checks which tools a fully prepaid craft asks for when one cached tool is gone. The
/// `test_rock_two_tools` recipe needs `test_battery_tool` and one of `test_hacksaw`,
/// `test_boltcutter` or `test_charged_sheath`. The craft paid for the battery tool at the start and
/// cached the hacksaw. The avatar has an empty battery tool and no hacksaw. With a bolt cutter, the
/// test expects the craft to continue and stay prepaid. With a charged sheath, the test expects the
/// craft to continue, to charge the sheath each step and to keep the battery tool at 0 charges. The
/// next step needs the empty battery tool but no charges for it. The test expects the step to pass
/// with the empty battery tool and to stop after the avatar loses it.
TEST_CASE(
    "continues a prepaid craft with a new tool for the missing one", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_two_tools"), 10);
    craft->set_var("craft_tools_fully_prepaid", 1);
    craft->set_cached_tool_selections(
        {comp_selection<tool_comp>(usage_from::player, tool_comp(itype_id("test_battery_tool"), 10)),
         comp_selection<tool_comp>(usage_from::player, tool_comp(itype_id("test_hacksaw"), -1))});
    you.i_add(item::spawn("test_battery_tool"));
    const auto cached_tools = [&] {
        auto tools = std::vector<std::pair<std::string, int>>{};
        for (const auto& sel : craft->get_cached_tool_selections()) {
            tools.emplace_back(sel.comp.type.str(), sel.comp.count);
        }
        return tools;
    };

    SECTION("with a tool that needs no charges") {
        you.i_add(item::spawn("test_boltcutter"));
        you.invalidate_crafting_inventory();
        CHECK(you.can_continue_craft(*craft));
        CHECK(craft->get_var("craft_tools_fully_prepaid", 0) == 1);
        CHECK(cached_tools()
              == std::vector<
                  std::pair<std::string, int>>{{"test_battery_tool", 10}, {"test_boltcutter", -1}});
    }
    SECTION("with a charged tool") {
        auto& sheath = you.i_add(item::spawn("test_charged_sheath"));
        sheath.ammo_set(sheath.ammo_default(), 100);
        you.invalidate_crafting_inventory();
        CHECK(you.can_continue_craft(*craft));
        CHECK(craft->get_var("craft_tools_fully_prepaid", 0) == 0);
        CHECK(cached_tools()
              == std::vector<std::pair<
                  std::string, int>>{{"test_battery_tool", 0}, {"test_charged_sheath", 10}});
        CHECK(you.craft_consume_tools(*craft, 1, false));
        you.use_amount(itype_id("test_battery_tool"), 1);
        CHECK_FALSE(you.craft_consume_tools(*craft, 1, false));
    }
}

/// Checks a paused craft with a charged tool that is a stack counted by charges. A craft that
/// paid all of its charges at the start used up the stack, for example 3 water for a tin. A batch
/// of 10 of the `test_rock_spread_tool` recipe uses 3 `test_spread` for each item, so 1 charge for
/// each 5% step. The avatar has no spread. The test expects a refusal when the craft is not
/// prepaid, and success when it is prepaid. With the spread kept at 0 charges, the test expects
/// `craft_consume_tools` to continue without the spread.
TEST_CASE(
    "continues a prepaid craft after its charged tool stack is used up",
    "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_spread_tool"), 10);
    const auto cache_spread = [&](int count) {
        craft->set_cached_tool_selections({comp_selection<
            tool_comp>(usage_from::player, tool_comp(itype_id("test_spread"), count))});
    };

    SECTION("not prepaid") {
        cache_spread(3);
        CHECK_FALSE(you.can_continue_craft(*craft));
    }
    SECTION("fully prepaid") {
        cache_spread(3);
        craft->set_var("craft_tools_fully_prepaid", 1);
        CHECK(you.can_continue_craft(*craft));
    }
    SECTION("kept at 0 charges") {
        cache_spread(0);
        CHECK(you.craft_consume_tools(*craft, 1, false));
    }
}

/// Checks a paused craft whose next step uses no charges of its charged tool. A step uses 1/20 of
/// the full charges, rounded down. One `test_rock_battery_tool` uses 10 charges of
/// `test_battery_tool`, so a step uses 0 charges. The test caches that tool and gives the avatar
/// an empty one. It expects the craft to continue, and to stop when the avatar has no tool.
TEST_CASE(
    "continues a paused craft whose next step uses no charges", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_battery_tool"));
    craft->set_cached_tool_selections({comp_selection<
        tool_comp>(usage_from::player, tool_comp(itype_id("test_battery_tool"), 10))});

    SECTION("with an empty tool") {
        auto& tool = you.i_add(item::spawn("test_battery_tool"));
        tool.ammo_set(tool.ammo_default(), 0);
        you.invalidate_crafting_inventory();
        CHECK(you.can_continue_craft(*craft));
    }
    SECTION("without the tool") { CHECK_FALSE(you.can_continue_craft(*craft)); }
}

/// Checks that a craft activity charges its tools each step when the craft is not prepaid. A
/// crafting failure can select a new charged tool in the middle of the activity and clear the
/// prepaid var. The test starts a prepaid activity on a `test_rock_battery_tool` craft without the
/// var, runs it past the first 5% step and expects `test_battery_tool` to lose charges.
TEST_CASE(
    "charges tools each step after the prepaid var is cleared", "[crafting][craft_continue]") {
    clear_all_state();
    set_time(calendar::turn_zero + 12_hours);
    auto& you = get_avatar();
    auto& tool = you.i_add(item::spawn("test_battery_tool"));
    tool.ammo_set(tool.ammo_default(), 100);
    const auto tools = std::vector{comp_selection<
        tool_comp>(usage_from::player, tool_comp(itype_id("test_battery_tool"), 10))};
    auto& craft = you.i_add(make_paused_craft(recipe_id("test_rock_battery_tool"), 10));
    craft.set_cached_tool_selections(tools);
    craft.set_next_failure_point(you);
    auto act = std::make_unique<player_activity>(std::make_unique<craft_activity_actor>(
        &craft.get_making(), 10, 0, you.abs_pos(), std::vector<comp_selection<item_comp>>{}, tools,
        true, false));
    act->targets.emplace_back(craft);
    you.assign_activity(std::move(act));

    for (auto turn = 0; turn < 1000 && craft.get_counter() < 500'000; ++turn) {
        you.set_moves(100);
        you.activity->do_turn(you);
    }
    REQUIRE(craft.get_counter() >= 500'000);
    CHECK(tool.ammo_remaining() < 100);
}
