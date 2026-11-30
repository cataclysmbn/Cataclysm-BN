#include "action_time_scale.h"
#include "addiction.h"
#include "avatar.h"
#include "calendar.h"
#include "catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "character.h"
#include "debug.h"
#include "event.h"
#include "event_bus.h"
#include "init.h"
#include "json.h"
#include "morale_types.h"
#include "pldata.h"
#include "state_helpers.h"
#include "type_id.h"

#include <sstream>
#include <string>
#include <vector>

namespace {

class addiction_event_recorder: public event_subscriber {
public:
    void notify(const cata::event& e) override { events.push_back(e); }

    std::vector<cata::event> events;
};

auto addiction_from_json(const std::string& json) -> addiction {
    auto buffer = std::istringstream(json);
    auto jsin = JsonIn(buffer);
    auto result = addiction();
    result.deserialize(jsin);
    return result;
}

} // namespace

/// Parity, save-compat and event coverage for the JSON `addiction_type`
/// registry that replaced the hardcoded addiction tables.
TEST_CASE("json_addiction_types", "[addiction]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& who = get_avatar();

    SECTION("addiction types are loaded from json") {
        const auto marloss_r = addiction_type_id("marloss_r");
        REQUIRE(marloss_r.is_valid());
        const auto& data = marloss_r.obj();
        CHECK(data.name.translated() == "Marloss berries");
        CHECK(data.description.translated() == "You should try some of those pink berries.");
        CHECK(data.craving_morale == MORALE_CRAVING_MARLOSS);
        CHECK(data.on_withdrawal.empty());

        CHECK(addiction_id_from_legacy(add_type::ALCOHOL) == addiction_type_id("alcohol"));
        CHECK(legacy_add_type(addiction_type_id("opiate")) == add_type::PKILLER);
        CHECK(addiction_type_name(addiction_type_id("sleeping pill")) == "sleeping pills");
        CHECK(addiction_craving(addiction_type_id("crack")) == MORALE_CRAVING_CRACK);
    }

    SECTION("the status UI keeps the old withdrawal names") {
        CHECK(addiction_name(addiction(addiction_type_id("nicotine"))) == "Nicotine Withdrawal");
        CHECK(addiction_name(addiction(addiction_type_id("sleeping pill")))
              == "Sleeping Pill Dependence");
        CHECK(addiction_name(addiction(addiction_type_id("crack"))) == "Crack Cocaine Withdrawal");
        CHECK(addiction_name(addiction(addiction_type_id("marloss_r"))) == "Marloss Longing");
        CHECK(addiction_name(addiction(addiction_type_id("marloss_b"))) == "Marloss Desire");
        CHECK(addiction_name(addiction(addiction_type_id("marloss_y"))) == "Marloss Cravings");
        // A type without withdrawal_name falls back to its name.
        CHECK(addiction_name(addiction(addiction_type_id("test_lua_addiction")))
              == "TEST lua addiction");
    }

    SECTION("every legacy enum maps to a json type and back") {
        for (auto i = 1; i < static_cast<int>(add_type::NUM_ADD_TYPES); ++i) {
            const auto legacy = static_cast<add_type>(i);
            CAPTURE(io::enum_to_string(legacy));
            const auto id = addiction_id_from_legacy(legacy);
            REQUIRE(id.is_valid());
            CHECK(legacy_add_type(id) == legacy);
            const auto loaded = addiction_from_json(
                R"({"type_enum": )" + std::to_string(i) + R"(, "intensity": 3, "sated": 100})");
            CHECK(loaded.type == id);
        }
        CHECK(legacy_add_type(addiction_type_id("test_lua_addiction")) == add_type::NONE);
    }

    SECTION("addiction serialization roundtrips old and new save formats") {
        // Old saves store the legacy enum as an int ("type_enum": 12 == MARLOSS_B)
        const auto old_format = addiction_from_json(
            R"({"type_enum": 12, "intensity": 3, "sated": 100})");
        CHECK(old_format.type == addiction_type_id("marloss_b"));
        CHECK(old_format.intensity == 3);

        const auto new_format = addiction_from_json(
            R"({"type": "marloss_y", "intensity": 5, "sated": 100})");
        CHECK(new_format.type == addiction_type_id("marloss_y"));
        CHECK(new_format.intensity == 5);

        std::ostringstream out;
        auto jsout = JsonOut(out);
        new_format.serialize(jsout);
        const auto serialized = out.str();
        CHECK(serialized.find("\"type\"") != std::string::npos);
        CHECK(serialized.find("marloss_y") != std::string::npos);
        CHECK(serialized.find("type_enum") == std::string::npos);
    }

    SECTION("gaining and losing an addiction sends events with its id") {
        // JSON-only types send the events too, so the memorial logs them.
        addiction_event_recorder recorder;
        get_event_bus().subscribe(&recorder);

        who.add_addiction(addiction_type_id("test_lua_addiction"), 200);
        who.rem_addiction(addiction_type_id("test_lua_addiction"));

        REQUIRE(recorder.events.size() == 2);
        CHECK(recorder.events[0].type() == event_type::gains_addiction);
        CHECK(recorder.events[0].get<addiction_type_id>("addiction")
              == addiction_type_id("test_lua_addiction"));
        CHECK(recorder.events[0].get<character_id>("character") == who.getID());
        CHECK(recorder.events[1].type() == event_type::loses_addiction);
        CHECK(recorder.events[1].get<addiction_type_id>("addiction")
              == addiction_type_id("test_lua_addiction"));
    }

    SECTION("loading a character drops addictions whose type no longer exists") {
        // For example an addiction from a mod that was removed from the world.
        auto saved = avatar();
        saved.addictions.emplace_back(addiction_type_id("removed_mod_addiction"), 5);
        saved.addictions.emplace_back(addiction_type_id("alcohol"), 5);
        std::ostringstream out;
        auto jsout = JsonOut(out);
        saved.serialize(jsout);

        auto buffer = std::istringstream(out.str());
        auto jsin = JsonIn(buffer);
        auto loaded = avatar();
        loaded.deserialize(jsin);
        REQUIRE(loaded.addictions.size() == 1);
        CHECK(loaded.addictions.front().type == addiction_type_id("alcohol"));
    }
}

/// The callback is added to the live `game` table and removed afterwards, so
/// other tests keep their Lua state.
TEST_CASE("json_addiction_lua_withdrawal", "[addiction][lua]") {
    clear_all_state();
    auto& lua = DynamicDataLoader::get_instance().lua->lua;
    const auto cleanup = on_out_of_scope([&]() {
        lua.safe_script(R"(
            game.addiction_functions["test_addiction_withdrawal"] = nil
            test_data = nil
            test_avatar = nil
        )");
        clear_all_state();
    });

    auto& who = get_avatar();
    auto test_data = lua.create_table();
    lua.globals()["test_data"] = test_data;
    const auto script = lua.safe_script(
        R"(
        game.addiction_functions["test_addiction_withdrawal"] = function( params )
            test_data.withdrawal_called = true
            test_data.withdrawal_char = params.char ~= nil
            test_data.withdrawal_addiction = params.addiction
            test_data.withdrawal_intensity = params.intensity
            test_data.withdrawal_sated = params.sated
        end
    )",
        sol::script_pass_on_error);
    REQUIRE(script.valid());

    SECTION("lua on_withdrawal replaces the hardcoded behavior") {
        auto lua_addiction = addiction(addiction_type_id("test_lua_addiction"), 10);
        lua_addiction.sated = -1_turns;
        addict_effect(who, lua_addiction);

        CHECK(test_data.get<bool>("withdrawal_called"));
        CHECK(test_data.get<bool>("withdrawal_char"));
        CHECK(test_data.get<std::string>("withdrawal_addiction") == "test_lua_addiction");
        CHECK(test_data.get<int>("withdrawal_intensity") == 10);
        CHECK(test_data.get<int>("withdrawal_sated") == -1);
    }

    SECTION("core types run the C++ behavior and don't call lua") {
        auto marloss = addiction(addiction_type_id("marloss_b"), 10);
        marloss.sated = -1_turns;
        addict_effect(who, marloss);
        auto alcohol = addiction(addiction_type_id("alcohol"), 10);
        addict_effect(who, alcohol);
        CHECK_FALSE(test_data.get<sol::object>("withdrawal_called").valid());
    }

    SECTION("lua-defined addictions work through the character api by id string") {
        lua["test_avatar"] = &who;
        const auto add_via_lua = lua.safe_script(
            R"(
            test_avatar:add_addiction( "test_lua_addiction", 200 )
            assert( test_avatar:addiction_level( "test_lua_addiction" ) == 1 )
            assert( test_avatar:has_addiction( "marloss_b" ) == false )
        )",
            sol::script_pass_on_error);
        CHECK(add_via_lua.valid());
        CHECK(who.addiction_level(addiction_type_id("test_lua_addiction")) == 1);
        who.rem_addiction(addiction_type_id("test_lua_addiction"));
        CHECK(who.addiction_level(addiction_type_id("test_lua_addiction")) == 0);
    }

    SECTION("the character api accepts the AddictionType enum") {
        // The legacy enum resolves through the same map as old saves:
        // CIG is the "nicotine" JSON type. A new addiction starts at
        // intensity 1, below MIN_ADDICTION_LEVEL, so has_addiction only
        // reports it once it grows.
        lua["test_avatar"] = &who;
        const auto add_via_lua = lua.safe_script(
            R"(
            test_avatar:add_addiction( AddictionType.CIG, 200 )
            assert( test_avatar:addiction_level( AddictionType.CIG ) == 1 )
            assert( test_avatar:addiction_level( "nicotine" ) == 1 )
            assert( test_avatar:has_addiction( "nicotine" ) == false )
            test_avatar:rem_addiction( AddictionType.CIG )
            assert( test_avatar:addiction_level( AddictionType.CIG ) == 0 )
            assert( test_avatar:addiction_level( "nicotine" ) == 0 )
        )",
            sol::script_pass_on_error);
        // Surface the script's own assert() text, which names the step that broke.
        if (!add_via_lua.valid()) { FAIL(add_via_lua.get<sol::error>().what()); }
        CHECK(who.addiction_level(addiction_type_id("nicotine")) == 0);
    }

    SECTION("an unknown id from lua is reported, not silently ignored") {
        lua["test_avatar"] = &who;
        const auto message = capture_debugmsg_during([&]() {
            const auto script = lua.safe_script(
                R"(
                test_avatar:add_addiction( "no_such_addiction", 1 )
            )",
                sol::script_pass_on_error);
            CHECK(script.valid());
        });
        CHECK(message.find("unknown addiction type \"no_such_addiction\"") != std::string::npos);
        CHECK(who.addiction_level(addiction_type_id("no_such_addiction")) == 0);
    }
}

/// Data-defined timing: `sated_time` sets how long one dose keeps the
/// addiction sated, `withdrawal_interval` spreads the withdrawal ticks over
/// time instead of every turn. Checked against the TEST_DATA type
/// `test_timed_addiction` (6-hour doses, 10-turn withdrawal interval).
TEST_CASE("json_addiction_withdrawal_timing", "[addiction][lua]") {
    clear_all_state();
    auto& lua = DynamicDataLoader::get_instance().lua->lua;
    const auto cleanup = on_out_of_scope([&]() {
        lua.safe_script(R"(
            game.addiction_functions["test_timed_withdrawal"] = nil
            test_data = nil
        )");
        clear_all_state();
    });

    auto& who = get_avatar();
    const auto timed = addiction_type_id("test_timed_addiction");

    auto test_data = lua.create_table();
    lua.globals()["test_data"] = test_data;
    const auto script = lua.safe_script(
        R"(
        game.addiction_functions["test_timed_withdrawal"] = function( params )
            test_data.timed_calls = ( test_data.timed_calls or 0 ) + 1
        end
    )",
        sol::script_pass_on_error);
    REQUIRE(script.valid());

    SECTION("a dose sates for the type's sated_time") {
        // Types without the field keep the legacy 2-hour default.
        CHECK(addiction_type_id("test_lua_addiction").obj().sated_time == 2_hours);
        CHECK(timed.obj().sated_time == 6_hours);
        CHECK(timed.obj().withdrawal_interval == 10_turns);

        who.add_addiction(timed, 200);
        REQUIRE(who.addictions.size() == 1);
        // New addictions start with the 1-hour default sated timer; a dose
        // taken after it ran out resets it to the type's sated_time.
        who.addictions.back().sated = -1_turns;
        who.add_addiction(timed, 200);
        CHECK(who.addictions.back().sated == 6_hours);
    }

    SECTION("withdrawal ticks fire at the type's withdrawal_interval") {
        who.addictions.clear();
        who.addictions.emplace_back(timed, MIN_ADDICTION_LEVEL);
        who.addictions.back().sated = -1_turns;

        // Force a 1-turn tick per withdrawal tick so the 10-turn interval
        // counts down deterministically (1 turn == 1 second).
        const auto tick_scope = action_time_scale::scoped_calendar_turns_this_tick(1);
        process_withdrawal_tick(who, who.addictions.back());
        CHECK(test_data.get<int>("timed_calls") == 1);
        CHECK(who.addictions.back().withdrawal_timer == 10_turns);

        // Counts down without firing for the whole interval.
        for (int i = 0; i < 10; ++i) { process_withdrawal_tick(who, who.addictions.back()); }
        CHECK(test_data.get<int>("timed_calls") == 1);
        process_withdrawal_tick(who, who.addictions.back());
        CHECK(test_data.get<int>("timed_calls") == 2);
    }
}
