#include "../src/map/map.h"
#include "activity_skip_wait_helpers.h"
#include "activity_time_cadence.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "clzones.h"
#include "game.h"
#include "item.h"
#include "map/field.h"
#include "map/field_type.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap.h"
#include "morale_types.h"
#include "player_activity.h"
#include "rng.h"
#include "timed_event.h"
#include "utils/string_formatter.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <ranges>
#include <string>
#include <vector>

namespace {

/// Weather and length of one wait.
struct wait_conditions {
    std::string weather = "clear";
    units::temperature temperature = 18_c;
    time_duration duration = 2_hours;
    bool skip_windows = true;
};

/// Waits in the field under @p conditions at TIME_ACTION_SCALE @p scale. The avatar starts with
/// a 3 hour test_high effect (+25 morale) and a decaying food morale bonus. The RNG starts from
/// the same seed for every scale.
auto wait_at_scale(const int scale, const wait_conditions& conditions = {}) -> wait_end_state {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", std::to_string(scale));
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id(conditions.weather), conditions.temperature);
    // A timed event in the next 5 minutes blocks the skip window.
    for (auto t = 5_minutes; !conditions.skip_windows && t <= conditions.duration; t += 5_minutes) {
        g->timed_events.add(TIMED_EVENT_NULL, calendar::turn + t);
    }
    rng_set_engine_seed(1);
    g->u.add_effect(efftype_id("test_high"), 3_hours);
    g->u.add_morale(morale_type("morale_food_good"), 20, 20, 3_hours, 1_hours);

    const auto state = wait_through_activity(conditions.duration);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    return *state;
}

/// Checks morale within 1 and the temperature of each body part within 50 millidegrees.
auto check_same_body(const wait_end_state& exact, const wait_end_state& coarse) -> void {
    CHECK(exact.morale == Approx(coarse.morale).margin(1));
    for (const auto& [bp, temperature] : exact.body_temperature) {
        CAPTURE(bp.str());
        CHECK(units::to_millidegree_celsius(temperature)
              == Approx(units::to_millidegree_celsius(coarse.body_temperature.at(bp))).margin(50));
    }
}

/// Starts an activity on the tile east of the avatar.
using activity_start = std::function<auto(const tripoint_bub_ms&)->void>;

const auto activity_starts = std::map<std::string, activity_start>{
    {"cracking", [](const auto&) { start_cracking(30_minutes); }},
    {"fill pit",
     [](const auto& target) {
         g->m.ter_set(target, ter_str_id("t_pit_shallow"));
         g->u.assign_activity(activity_id("ACT_FILL_PIT"), to_moves<int>(10_minutes));
         g->u.activity->placement = bub_to_abs(target);
     }},
    {"move loot",
     [](const auto& target) {
         auto& zones = zone_manager::get_manager();
         const auto dump = bub_to_abs(g->u.bub_pos() + point_west);
         zones.add("unsorted", zone_type_id("LOOT_UNSORTED"), faction_id("your_followers"), false,
                   true, bub_to_abs(target), bub_to_abs(target));
         zones.add("dump", zone_type_id("LOOT_DUMP"), faction_id("your_followers"), false, true,
                   dump, dump);
         for (auto i = 0; i < 100; ++i) { g->m.add_item(target, item::spawn(itype_id("rock"))); }
         g->u.assign_activity(activity_id("ACT_MOVE_LOOT"));
     }},
};

/// The world_around_avatar text at the end of each activity.
const auto expected_worlds = std::map<std::string, std::string>{
    {"cracking", " | t_grass f_safe_c | t_grass f_null"},
    {"fill pit", " | t_dirt f_null | t_grass f_null"},
    {"move loot", " | t_grass f_null | t_grass f_null rock:100"},
};

/// Terrain, furniture and item counts east and west of the avatar.
auto world_around_avatar() -> std::string {
    auto text = std::string{};
    for (const auto p : {g->u.bub_pos() + point_east, g->u.bub_pos() + point_west}) {
        text += string_format(" | %s %s", g->m.ter(p).id().str(), g->m.furn(p).id().str());
        auto counts = std::map<std::string, int>{};
        for (const auto* it : g->m.i_at(p)) { counts[it->typeId().str()] += it->count(); }
        for (const auto& [id, count] : counts) { text += string_format(" %s:%d", id, count); }
    }
    return text;
}

struct activity_result {
    wait_end_state state;
    std::string world;
};

/// Runs the activity @p name in the field at TIME_ACTION_SCALE 100 from RNG seed 1 and checks
/// that it ends within 2 hours. Without @p skip_windows a timed event every 5 minutes blocks the
/// skip window.
auto run_activity_case(const std::string& name, const bool skip_windows) -> activity_result {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    for (auto t = 5_minutes; !skip_windows && t <= 3_hours; t += 5_minutes) {
        g->timed_events.add(TIMED_EVENT_NULL, calendar::turn + t);
    }
    rng_set_engine_seed(1);
    const auto start_turn = calendar::turn;
    activity_starts.at(name)(g->u.bub_pos() + point_east);
    REQUIRE(g->u.activity->id() != activity_id::NULL_ID());
    const auto state = run_activity(2_hours);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    REQUIRE(state->turn < start_turn + 2_hours);
    return {.state = *state, .world = world_around_avatar()};
}

} // namespace

/// Activities that the skip window runs: each one ends with the expected map and the same avatar
/// state in a run with skip windows and a run where timed events block them.
/// The skip run takes less than a tenth of the do_turn calls.
TEST_CASE(
    "activities give the same end state with and without skip windows",
    "[activity][fixed_window]") {
    const auto name = GENERATE(from_range(
        activity_starts | std::views::keys | std::ranges::to<std::vector<std::string>>()));
    CAPTURE(name);
    const auto normal = run_activity_case(name, false);
    const auto skip = run_activity_case(name, true);
    CHECK(normal.world == expected_worlds.at(name));
    CHECK(skip.world == normal.world);
    CHECK(to_turn<int>(skip.state.turn) == Approx(to_turn<int>(normal.state.turn)).margin(1));
    CHECK(skip.state.stored_kcal == Approx(normal.state.stored_kcal).margin(10));
    CHECK(skip.state.thirst == Approx(normal.state.thirst).margin(1));
    CHECK(skip.state.fatigue == Approx(normal.state.fatigue).margin(1));
    CHECK(skip.state.stamina == normal.state.stamina);
    CHECK(skip.state.do_turn_calls * 10 < normal.state.do_turn_calls);
}

/// A refused activity makes do_turn wait 1 minute before it checks the skip window again. Zone
/// activities such as ACT_MULTIPLE_CHOP_TREES are refused and hand the work to a new activity,
/// which must not wait. Here ACT_MULTIPLE_CHOP_TREES finds no trees and is refused, and the avatar
/// resumes a 10 minute wait. The next do_turn skips a full window.
TEST_CASE("a new activity skips time right after a refused one", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    g->u.set_moves(100);
    g->u.assign_activity(activity_id("ACT_MULTIPLE_CHOP_TREES"));
    g->u.backlog.push_front(
        std::make_unique<player_activity>(activity_id("ACT_WAIT"), to_moves<int>(10_minutes), 0));
    g->u.backlog.front()->auto_resume = true;
    REQUIRE_FALSE(g->do_turn());
    REQUIRE(g->u.activity->id() == activity_id("ACT_WAIT"));
    const auto start_turn = calendar::turn;
    REQUIRE_FALSE(g->do_turn());
    CHECK(calendar::turn == start_turn + activity_time_cadence::fixed_window());
}

/// The same refused activity keeps the 1 minute wait. The test adds a timed event at the current
/// turn. The event makes the game refuse the skip window for a 10 minute wait and runs in that
/// turn. The next do_turn runs 1 turn, and the first do_turn 1 minute after the refusal skips a
/// full window.
TEST_CASE(
    "a refused activity waits 1 minute for the next skip window", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    g->u.set_moves(100);
    g->u.assign_activity(activity_id("ACT_WAIT"), to_moves<int>(10_minutes), 0);
    g->timed_events.add(TIMED_EVENT_NULL, calendar::turn);
    const auto refused_turn = calendar::turn;
    REQUIRE_FALSE(g->do_turn());
    REQUIRE_FALSE(g->timed_events.next_event_time());
    REQUIRE_FALSE(g->do_turn());
    CHECK(to_turns<int>(calendar::turn - refused_turn) == 2);
    while (calendar::turn < refused_turn + 1_minutes) { REQUIRE_FALSE(g->do_turn()); }
    const auto start_turn = calendar::turn;
    REQUIRE_FALSE(g->do_turn());
    CHECK(calendar::turn == start_turn + activity_time_cadence::fixed_window());
}

TEST_CASE(
    "waiting gives the same end state at TIME_ACTION_SCALE 100 and 10",
    "[activity][fixed_window][speed]") {
    const auto exact = wait_at_scale(100);
    const auto coarse = wait_at_scale(10);

    // The scale reaches the skip window: 1 calendar turn per tick at 100, 10 at 10.
    CHECK(exact.tick_turns == 1);
    CHECK(coarse.tick_turns == 10);
    // Most of the wait passes inside skip windows. Without them, one do_turn call per tick
    // takes 7200 calls at scale 100 and 720 at scale 10; 24 windows of 5 minutes take about 100.
    const auto windows =
        to_turns<int>(2_hours) / to_turns<int>(activity_time_cadence::fixed_window());
    CHECK(exact.do_turn_calls <= windows * 5);
    CHECK(coarse.do_turn_calls <= windows * 5);

    // Not checked yet, as they differ today: calendar::turn and the test_high duration.
    CHECK(exact.stored_kcal == Approx(coarse.stored_kcal).margin(10));
    CHECK(exact.thirst == Approx(coarse.thirst).margin(1));
    CHECK(exact.fatigue == Approx(coarse.fatigue).margin(1));
    check_same_body(exact, coarse);
    const auto effect_names = [](const wait_end_state& s) {
        return s.effect_durations | std::views::keys | std::ranges::to<std::vector>();
    };
    REQUIRE(effect_names(exact) == effect_names(coarse));
    CHECK(exact.effect_durations.at("happy:num_bp") == coarse.effect_durations.at("happy:num_bp"));
}

/// A chicken appears at the first spawn check of a 10 minute wait. The wait still ends after
/// exactly 10 minutes.
TEST_CASE("wait ends on time when a monster appears", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    g->m.add_spawn(mtype_id("mon_chicken"), 1, tripoint_bub_ms(60, 30, 0));
    const auto end_turn = calendar::turn + 10_minutes;

    const auto state = wait_through_activity(10_minutes);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    CHECK(g->num_creatures() == 2);
    CHECK(to_turn<int>(state->turn) == to_turn<int>(end_turn));
}

// Body temperature converges and rain wets once per call, so a 10-turn tick needs 10 calls, inside
// and outside skip windows.
TEST_CASE(
    "waiting in cold or rain gives the same body state at TIME_ACTION_SCALE 100 and 10",
    "[activity][fixed_window][speed]") {
    const auto [weather, temperature] = GENERATE(table<std::string, units::temperature>({
        {"clear", -10_c},
        {"rain", 10_c},
    }));
    const auto skip_windows = GENERATE(true, false);
    CAPTURE(weather, skip_windows);
    const auto conditions = wait_conditions{
        .weather = weather,
        .temperature = temperature,
        // Without skip windows scale 100 takes 1 do_turn call per turn.
        .duration = skip_windows ? 1_hours : 10_minutes,
        .skip_windows = skip_windows,
    };
    const auto exact = wait_at_scale(100, conditions);
    const auto coarse = wait_at_scale(10, conditions);
    REQUIRE(coarse.tick_turns == 10);
    // Without skip windows each 10-turn tick is one do_turn call.
    if (!skip_windows) { REQUIRE(coarse.do_turn_calls == to_turns<int>(10_minutes) / 10); }
    check_same_body(exact, coarse);
}

// Issue 11046: the avatar refuels the fireplace from a firewood source, so the fire burns for the
// whole hour. The wait still skips time in 5-minute windows.
TEST_CASE("waiting next to a refueled fireplace skips time", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::fireplace);
    hold_weather(weather_type_id("clear"), 18_c);

    const auto state = wait_through_activity(1_hours);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    CHECK(g->m.get_field(g->u.bub_pos() + fireplace_fire, fd_fire) != nullptr);
    CHECK(g->m.i_at(g->u.bub_pos() + fireplace_pile).size() < 30);
    const auto windows =
        to_turns<int>(1_hours) / to_turns<int>(activity_time_cadence::fixed_window());
    CHECK(state->do_turn_calls <= windows * 5);
}

// A fire that can spread does not stop the skip window. The fire starts on the last tile of a
// submap and burns a line of 24 webs through the next 2 submaps within one 5-minute window. Blood
// in the last submap ages the full 5 minutes, also the turns before the fire reached it.
TEST_CASE("waiting near a spreading fire skips time", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    // The avatar stands 6 tiles east of a submap border, so x + 5 is the last tile of a submap.
    const auto fire = g->u.bub_pos() + point(5, 24);
    g->m.add_field(fire, fd_fire, 2);
    for (auto i = 1; i <= 24; ++i) { g->m.add_field(fire + point(i, 0), fd_web, 1); }
    const auto blood = fire + point(24, 1);
    g->m.add_field(blood, fd_blood, 1);

    const auto state = wait_through_activity(5_minutes);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    // Fire removes a web in the tile it spreads to.
    const auto webs_left = std::ranges::count_if(std::views::iota(1, 25), [&](int i) {
        return g->m.get_field(fire + point(i, 0), fd_web) != nullptr;
    });
    CHECK(webs_left == 0);
    const auto* blood_field = g->m.get_field(blood, fd_blood);
    REQUIRE(blood_field != nullptr);
    CHECK(blood_field->get_field_age() == 5_minutes);
    CHECK(state->do_turn_calls <= 5);
}

/// The avatar moves to a neighbor submap during a skip window. Each submap must age once for the
/// window, also a submap that enters or leaves the loaded map. A rift (fd_fatigue, intensity 3)
/// under the avatar teleports it 2 to 12 tiles on the first tick. Rock fills the rest of the
/// avatar's submap, so the avatar lands in a neighbor submap and the map shifts by 1 submap. A web
/// does not decay and ages 1 turn per turn. Webs lie in the middle of the map, on each edge, and
/// just outside each edge, in the row or column of the avatar. For each web, the age plus the turns
/// that the next load adds (calendar::turn - last_touched) must equal the time of the window. Each
/// web tile also holds an active rock with a counter. A rock in the map at the end must count down
/// 1 per turn while its submap is simulated: the whole window, or since the submap entered the map
/// 10 turns in.
TEST_CASE("a submap that loads during a skip window ages once", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    // 10 turns per tick, so the map shifts 10 turns into the window.
    const auto action_scale = override_option("TIME_ACTION_SCALE", "10");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    const auto home = project_to<coords::sm>(g->u.abs_pos());
    const auto corner = project_to<coords::ms>(home) + tripoint_rel_ms(SEEX - 1, SEEY - 1, 0);
    for (const auto& p : tripoint_range<tripoint_abs_ms>(project_to<coords::ms>(home), corner)) {
        if (p != corner) { g->m.ter_set(abs_to_bub(p), ter_id("t_rock")); }
    }
    g->u.setpos(abs_to_bub(corner));
    auto& buffer = MAPBUFFER;
    // Add the rift through the mapbuffer. Through map::add_field, the avatar teleports at once.
    REQUIRE(buffer.add_field(corner, {.type = fd_fatigue, .intensity = 3}));
    const auto origin = g->m.get_abs_sub();
    const auto size = g->m.getmapsize();
    const auto at = [&](int x, int y) { return tripoint_abs_sm(x, y, home.z()); };
    const auto webs = std::array{
        home + tripoint_rel_sm(2, 2, 0),     at(origin.x(), home.y()),
        at(origin.x() + size - 1, home.y()), at(home.x(), origin.y()),
        at(home.x(), origin.y() + size - 1), at(origin.x() - 1, home.y()),
        at(origin.x() + size, home.y()),     at(home.x(), origin.y() - 1),
        at(home.x(), origin.y() + size),
    };
    const auto generate = mapbuffer_lookup_options{
        .policy = mapbuffer_lookup_policy::load_or_generate};
    constexpr auto counter = 10'000;
    for (const auto& sm_pos : webs) {
        // Add and remove blood on the web tile, as clear_map does with the fields of an earlier
        // test. field_cache then lists the web tile 2 times, and the web must still age once.
        const auto tile = project_to<coords::ms>(sm_pos);
        REQUIRE(buffer.add_field(tile, {.type = fd_blood, .intensity = 1, .lookup = generate}));
        REQUIRE(buffer.remove_field(tile, fd_blood, generate));
        REQUIRE(buffer.add_field(tile, {.type = fd_web, .intensity = 1, .lookup = generate}));
        auto rock = item::spawn(itype_id("rock"));
        rock->activate();
        rock->set_counter(counter);
        REQUIRE(buffer.add_item(tile, std::move(rock), generate) == nullptr);
        buffer.find_resident_submap(sm_pos)->last_touched = calendar::turn;
    }
    g->u.set_moves(100);
    g->u.assign_activity(
        activity_id("ACT_WAIT"), to_moves<int>(activity_time_cadence::fixed_window()), 0);
    const auto start = calendar::turn;

    CHECK_FALSE(g->do_turn());

    const auto elapsed = calendar::turn - start;
    CAPTURE(to_turns<int>(elapsed));
    REQUIRE(project_to<coords::sm>(g->u.abs_pos()).xy() != home.xy());
    REQUIRE(g->m.get_abs_sub() != origin);
    const auto load = mapbuffer_lookup_options{.policy = mapbuffer_lookup_policy::load_from_disk};
    for (const auto& sm_pos : webs) {
        auto* const sm = buffer.resolve_submap(sm_pos, load);
        REQUIRE(sm != nullptr);
        CAPTURE(sm_pos.to_string(), g->m.contains_abs_sm(sm_pos));
        const auto age = sm->get_field(point_sm_ms(0, 0)).find_field(fd_web)->get_field_age();
        CHECK(to_turns<int>(age + (calendar::turn - sm->last_touched)) == to_turns<int>(elapsed));
        if (g->m.contains_abs_sm(sm_pos)) {
            const auto simulated = calendar::turn - std::max(start, sm->last_actualized);
            const auto& items = sm->get_items(point_sm_ms(0, 0));
            const auto rock = std::ranges::find_if(items, [](const item* it) {
                return it->typeId() == itype_id("rock");
            });
            REQUIRE(rock != items.end());
            CHECK(counter - (*rock)->get_counter() == to_turns<int>(simulated));
        }
    }
}

/// Checks that skip windows run during auto mining.
/// Auto mining sets an autowalk target on the mined tile. The avatar steps onto it when mining
/// ends. The test runs 30 minutes of a 2-hour ACT_PICKAXE on the east tile with that target set.
/// The activity does not finish, so the avatar needs no tool. Expect at most 5 do_turn calls per
/// 5-minute window. Without skip windows, do_turn runs once per turn: 1800 calls.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10325
TEST_CASE("auto mining skips time", "[activity][fixed_window]") {
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    auto& u = g->u;
    const auto rock = u.bub_pos() + tripoint_rel_ms::east();
    u.set_moves(100);
    u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(2_hours), 0);
    u.activity->placement = bub_to_abs(rock);
    REQUIRE(u.defer_move(rock));

    const auto end = calendar::turn + 30_minutes;
    auto calls = 0;
    while (u.activity && *u.activity && calendar::turn < end) {
        ++calls;
        REQUIRE_FALSE(g->do_turn());
    }
    REQUIRE(calendar::turn == end);
    REQUIRE(u.has_destination());
    const auto windows =
        to_turns<int>(30_minutes) / to_turns<int>(activity_time_cadence::fixed_window());
    CHECK(calls <= windows * 5);
}
