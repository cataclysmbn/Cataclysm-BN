#include "calendar.h"
#include "cata_utility.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "debug.h"
#include "game.h"
#include "init.h"
#include "map_helpers.h"
#include "mongroup.h"
#include "monster.h"
#include "monster_evolution/monster_evolution.h"
#include "mtype.h"
#include "options_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

#include <sstream>
#include <string>

namespace {

const auto first_stage = mtype_id("mon_test_evolve_first");
const auto second_stage = mtype_id("mon_test_evolve_second");
const auto growing = mtype_id("mon_test_lua_upgrade_zombie");
const auto young = mtype_id("mon_test_evolve_young");
const auto regressing = mtype_id("mon_test_evolve_regress");

/// Spawns a monster on a cleared map, 100 days into the cataclysm.
auto spawn_on_day_100(const mtype_id& id) -> monster& {
    clear_all_state();
    calendar::turn = calendar::start_of_cataclysm + 100_days;
    return spawn_test_monster(id.str(), tripoint_bub_ms{70, 70, 0});
}

auto calendar_day() -> int { return to_days<int>(calendar::turn - calendar::turn_zero); }

/// Makes the function returned by @p chunk the only `on_monster_try_evolve` hook.
auto set_evolve_hook(const std::string& chunk) -> void {
    auto& lua = DynamicDataLoader::get_instance().lua->lua;
    const auto result = lua.safe_script(chunk, sol::script_pass_on_error);
    REQUIRE(result.valid());
    auto hook_table = lua.create_table();
    hook_table[1] = result.get<sol::function>();
    lua["game"]["hooks"]["on_monster_try_evolve"] = hook_table;
}

} // namespace

/// The offset must move evolution without touching the calendar. A monster that is due in
/// ten days evolves as soon as the offset is ten, while a growing animal keeps its own date.
TEST_CASE("evolution day offset moves upgrades but not growth", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");

    auto& mon = spawn_on_day_100(first_stage);
    mon.set_upgrade_time(calendar_day() + 10);
    mon.try_upgrade(false);
    REQUIRE(mon.type->id == first_stage);

    auto& animal = spawn_test_monster(growing.str(), tripoint_bub_ms{72, 70, 0});
    animal.set_upgrade_time(calendar_day() + 10);

    monster_evolution::set_day_offset(10);
    CHECK(monster_evolution::today() == calendar_day() + 10);
    mon.try_upgrade(false);
    animal.try_upgrade(false);

    CHECK(mon.type->id == second_stage);
    CHECK(animal.type->id == growing);
}

/// `try_upgrade( true )` starts a new timer "now". With an offset, "now" is the day of the
/// evolution clock, so a freshly placed monster must not evolve at once.
TEST_CASE("pinned upgrade time starts on the evolution day", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    const auto always = override_option("ALWAYS_EVOLVE", "true");

    auto& mon = spawn_on_day_100(first_stage);
    monster_evolution::set_day_offset(500);
    mon.try_upgrade(true);

    CHECK(mon.type->id == first_stage);
    CHECK(mon.get_upgrade_time() > calendar_day() + 500);
}

/// The two setters let a mod freeze a monster and reschedule it. A type without an upgrade
/// path must stay frozen, because it has nothing to upgrade into.
TEST_CASE("monster upgrade setters", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");

    auto& mon = spawn_on_day_100(first_stage);
    mon.set_upgrade_time(0);
    mon.set_upgrades_enabled(false);
    CHECK_FALSE(mon.can_upgrade());
    mon.try_upgrade(false);
    CHECK(mon.type->id == first_stage);

    mon.set_upgrades_enabled(true);
    mon.try_upgrade(false);
    CHECK(mon.type->id == second_stage);

    mon.set_upgrades_enabled(true);
    CHECK_FALSE(mon.can_upgrade());

    mon.set_upgrade_time(-50);
    CHECK(mon.get_upgrade_time() == -1);
}

/// Growth counts calendar days and evolution counts days of the evolution clock. When an
/// upgrade moves a monster from one to the other, the next due date must move with it.
/// Otherwise a positive offset skips a whole stage, or delays the next one.
TEST_CASE("upgrade date follows the clock of the new type", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    const auto always = override_option("ALWAYS_EVOLVE", "true");

    SECTION("a grown animal does not evolve at once") {
        auto& mon = spawn_on_day_100(young);
        monster_evolution::set_day_offset(365);
        mon.set_upgrade_time(calendar_day());
        mon.try_upgrade(false);
        CHECK(mon.type->id == first_stage);
        CHECK(mon.get_upgrade_time() > monster_evolution::today());
    }

    SECTION("an evolution into a growing type starts growth today") {
        auto& mon = spawn_on_day_100(regressing);
        monster_evolution::set_day_offset(365);
        mon.set_upgrade_time(monster_evolution::today());
        mon.try_upgrade(false);
        CHECK(mon.type->id == young);
        CHECK(mon.get_upgrade_time() == calendar_day() + 14);
    }
}

/// A negative day asks for a new date. It must be counted from today, so that a mod can use
/// it to postpone an upgrade, and not from the start of the cataclysm.
TEST_CASE("a rerolled upgrade date starts today", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    const auto always = override_option("ALWAYS_EVOLVE", "true");

    auto& mon = spawn_on_day_100(first_stage);
    monster_evolution::set_day_offset(30);
    mon.set_upgrade_time(-1);
    CHECK(mon.get_upgrade_time() > monster_evolution::today());
    mon.try_upgrade(false);
    CHECK(mon.type->id == first_stage);

    auto& animal = spawn_test_monster(young.str(), tripoint_bub_ms{72, 70, 0});
    animal.set_upgrade_time(-1);
    CHECK(animal.get_upgrade_time() == calendar_day() + 14);
}

/// Each section registers one Lua hook, then lets a monster that is due try to upgrade.
TEST_CASE("on_monster_try_evolve hook", "[monster][evolution][lua]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    auto& lua = DynamicDataLoader::get_instance().lua->lua;
    auto hooks = lua["game"]["hooks"].get<sol::table>();
    const auto previous = hooks["on_monster_try_evolve"].get<sol::object>();
    const auto restore_hooks = on_out_of_scope([&]() {
        hooks["on_monster_try_evolve"] = previous;
        lua["evolve_calls"] = sol::lua_nil;
        lua["evolve_seen"] = sol::lua_nil;
    });
    lua["evolve_calls"] = 0;

    auto& mon = spawn_on_day_100(first_stage);
    const auto due = calendar_day();
    mon.set_upgrade_time(due);

    SECTION("the hook sees both types and can let the upgrade happen") {
        set_evolve_hook(R"(return function( params )
            evolve_seen = params.from:str() .. ">" .. params.into:str()
        end)");
        mon.try_upgrade(false);
        CHECK(mon.type->id == second_stage);
        CHECK(lua["evolve_seen"].get<std::string>()
              == "mon_test_evolve_first>mon_test_evolve_second");
    }

    SECTION("a denied upgrade stays due and is asked again") {
        set_evolve_hook(R"(return function( params )
            evolve_calls = evolve_calls + 1
            return false
        end)");
        mon.try_upgrade(false);
        mon.try_upgrade(false);
        CHECK(mon.type->id == first_stage);
        CHECK(mon.get_upgrade_time() == due);
        CHECK(lua["evolve_calls"].get<int>() == 2);
    }

    SECTION("the hook can pick another type") {
        set_evolve_hook(R"(return function( params )
            return { into = MonsterTypeId.new( "mon_zombie" ) }
        end)");
        mon.try_upgrade(false);
        CHECK(mon.type->id == mtype_id("mon_zombie"));
    }

    SECTION("a bad replacement is reported and the picked type is used") {
        set_evolve_hook(R"(return function( params )
            return { into = MonsterTypeId.new( "mon_does_not_exist" ) }
        end)");
        const auto message = capture_debugmsg_during([&]() { mon.try_upgrade(false); });
        CHECK(message.find("on_monster_try_evolve") != std::string::npos);
        CHECK(mon.type->id == second_stage);
    }

    SECTION("a hook cannot start a second upgrade of the same monster") {
        set_evolve_hook(R"(return function( params )
            evolve_calls = evolve_calls + 1
            if evolve_calls < 5 then params.monster:try_upgrade( false ) end
        end)");
        mon.try_upgrade(false);
        CHECK(lua["evolve_calls"].get<int>() == 1);
        CHECK(mon.type->id == second_stage);
    }
}

/// Monster groups have their own time limits (entry `starts` and group replacement), which
/// spawn evolved monsters directly. Both must follow the evolution clock.
TEST_CASE("evolution day offset moves monster group time limits", "[monster][evolution]") {
    clear_all_state();
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    calendar::turn = calendar::start_of_cataclysm + 1_days;

    const auto late = mongroup_id("GROUP_TEST_EVOLVE_LATE");
    const auto replaced = mongroup_id("GROUP_TEST_EVOLVE_REPLACED");
    // The load time of the data scales `starts`, so jump well past it.
    const auto starts_days = to_days<int>(late.obj().monsters.front().starts);
    REQUIRE(starts_days > 1);

    const auto spawned = [&]() {
        return MonsterGroupManager::GetResultFromGroup(late).front().name;
    };
    CHECK(spawned() == first_stage);
    CHECK(MonsterGroupManager::GetUpgradedMonsterGroup(replaced).id == replaced);

    monster_evolution::set_day_offset(starts_days + 100);
    CHECK(spawned() == second_stage);
    CHECK(MonsterGroupManager::GetUpgradedMonsterGroup(replaced).id == late);
}

/// A large negative offset must not move the clock before the cataclysm. Group entries
/// without a start time would then stop spawning.
TEST_CASE("negative evolution day offset stops at the cataclysm", "[monster][evolution]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    calendar::turn = calendar::start_of_cataclysm + 100_days;

    monster_evolution::set_day_offset(-1000000);
    CHECK(monster_evolution::day_offset() == -monster_evolution::max_day_offset);
    CHECK(monster_evolution::now() == time_point(calendar::start_of_cataclysm) + 1_turns);
}

/// The offset is part of the world: it is read back from the master save file.
TEST_CASE("evolution day offset loads from the master save", "[monster][evolution]") {
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });

    auto save = std::istringstream("# version 30\n{ \"evolution_day_offset\": 42 }");
    g->unserialize_master(save);

    CHECK(monster_evolution::day_offset() == 42);
}

/// Uses real bound objects to check the names and types that mods see.
TEST_CASE("evolution Lua bindings", "[monster][evolution][lua]") {
    const auto restore_turn = restore_on_out_of_scope<time_point>(calendar::turn);
    const auto restore_offset = on_out_of_scope([]() { monster_evolution::set_day_offset(0); });
    const auto factor = override_option("MONSTER_UPGRADE_FACTOR", "1.00");
    auto& lua = DynamicDataLoader::get_instance().lua->lua;
    const auto restore_global = on_out_of_scope([&]() { lua["evolve_monster"] = sol::lua_nil; });

    auto& mon = spawn_on_day_100(first_stage);
    lua["evolve_monster"] = &mon;
    const auto result = lua.safe_script(
        R"(
        local mt = evolve_monster:get_type():obj()
        assert( mt.upgrades )
        assert( mt.half_life == 10 )
        assert( mt.age_grow == -1 )
        assert( mt.upgrade_into:str() == "mon_test_evolve_second" )
        assert( mt.upgrade_group:is_null() )

        local day = gapi.get_evolution_day()
        gapi.set_evolution_day_offset( 7 )
        assert( gapi.get_evolution_day_offset() == 7 )
        assert( gapi.get_evolution_day() == day + 7 )

        evolve_monster:set_upgrades_enabled( false )
        assert( not evolve_monster:can_upgrade() )
        evolve_monster:set_upgrades_enabled( true )
        evolve_monster:set_upgrade_time( day + 30 )
        assert( evolve_monster:get_upgrade_time() == day + 30 )
    )",
        sol::script_pass_on_error);
    if (!result.valid()) { FAIL(result.get<sol::error>().what()); }
}
