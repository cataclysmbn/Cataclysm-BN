#include "../src/map/map.h"
#include "activity/player_activity.h"
#include "activity_skip_wait_helpers.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "event/timed_event.h"
#include "game/game.h"
#include "item/item.h"
#include "map/mapbuffer.h"
#include "map/submap.h"

namespace {

/// Sets up the field scene at @p after_sunset in clear weather, with a built lightmap.
auto start_after_sunset(const time_duration after_sunset) -> void {
    setup_wait_scene(wait_scene::field);
    calendar::turn = sunset(calendar::turn) + after_sunset;
    MAPBUFFER.for_each_simulated_submap([](const tripoint_abs_sm&, submap& sm) {
        sm.last_touched = calendar::turn;
    });
    hold_weather(weather_type_id("clear"), 18_c);
    g->reset_light_level();
    g->m.build_map_cache(g->get_levz());
}

/// Moves left of the mining job and the do_turn calls it took.
struct mining_end_state {
    int moves_left = 0;
    int do_turn_calls = 0;
};

/// The avatar mines in an open field for 30 minutes, starting 45 minutes after sunset. The 2-hour
/// job does not finish, so the avatar needs no tool. When @p skip_windows is false, add a timed
/// event every 5 minutes to keep skip windows off.
auto mine_into_night(const bool skip_windows) -> mining_end_state {
    const auto skip_options = skip_window_options{};
    start_after_sunset(45_minutes);
    for (auto t = 5_minutes; !skip_windows && t <= 30_minutes; t += 5_minutes) {
        g->timed_events.add(TIMED_EVENT_NULL, calendar::turn + t);
    }
    auto& u = g->u;
    u.set_moves(100);
    u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(2_hours), 0);
    u.activity->placement = u.abs_pos();

    const auto end = calendar::turn + 30_minutes;
    auto calls = 0;
    while (u.activity && *u.activity && calendar::turn < end) {
        ++calls;
        REQUIRE_FALSE(g->do_turn());
    }
    REQUIRE(calendar::turn == end);
    return {.moves_left = u.activity->get_moves_left(), .do_turn_calls = calls};
}

} // namespace

/// Checks that the avatar mines slower at nightfall in skip windows, as in normal turns. About 57
/// minutes after sunset, the avatar cannot see fine details and mines at about half speed. The
/// avatar mines into the night twice, with and without skip windows. Without windows, the avatar
/// must make less progress than 30 minutes at full speed. The light in a skip window is up to 5
/// minutes old, so the moves left must match within 2.5 minutes of mining at full speed. With the
/// dusk light kept for all windows, the avatar mines at full speed and makes about 7 minutes more
/// progress.
TEST_CASE("mines slower at nightfall with and without skip windows", "[activity][skip]") {
    const auto margin = to_moves<int>(5_minutes) / 2;
    const auto off = mine_into_night(false);
    const auto on = mine_into_night(true);
    CAPTURE(off.do_turn_calls, on.do_turn_calls);
    REQUIRE(on.do_turn_calls < off.do_turn_calls / 2);
    REQUIRE(off.moves_left > to_moves<int>(90_minutes) + margin);
    CHECK(on.moves_left == Approx(off.moves_left).margin(margin));
}

/// Checks that skip windows keep the light at the avatar current for an activity that the light
/// does not slow, such as waiting or sleeping. The avatar waits for 30 minutes from 45 minutes
/// after sunset. After the wait, the light at the avatar must equal the light of a newly built
/// lightmap. With the dusk light kept, a sleeper does not wake at dawn.
TEST_CASE("keeps the light current in skip windows while waiting", "[activity][skip]") {
    const auto skip_options = skip_window_options{};
    start_after_sunset(45_minutes);
    const auto dusk_light = g->m.ambient_light_at(g->u.bub_pos());

    const auto state = wait_through_activity(30_minutes);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    REQUIRE(state->do_turn_calls < 30);
    const auto light = g->m.ambient_light_at(g->u.bub_pos());
    g->m.invalidate_lightmap_caches();
    g->m.build_map_cache(g->get_levz());
    const auto fresh_light = g->m.ambient_light_at(g->u.bub_pos());
    REQUIRE(fresh_light < dusk_light);
    CHECK(light == Approx(fresh_light));
}

/// Checks that skip windows keep the light current for an activity that the light slows when a
/// light goes out at night. The avatar mines 4 hours after sunset on a tile with a lit torch. When
/// the first 5 minutes have passed, the test removes the torch. The next do_turn call must skip 5
/// minutes, and then the light at the avatar must equal the light of a newly built lightmap. With
/// the torch light kept, the avatar mines at full speed in the dark.
TEST_CASE("keeps the light current in skip windows when a light goes out", "[activity][skip]") {
    const auto skip_options = skip_window_options{};
    start_after_sunset(4_hours);
    auto& u = g->u;
    g->m.add_item(u.bub_pos(), item::spawn(itype_id("torch_lit")));
    g->m.build_map_cache(g->get_levz());
    const auto torch_light = g->m.ambient_light_at(u.bub_pos());
    u.set_moves(100);
    u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(2_hours), 0);
    u.activity->placement = u.abs_pos();
    const auto start = calendar::turn;
    while (calendar::turn < start + 5_minutes) { REQUIRE_FALSE(g->do_turn()); }

    g->m.i_clear(u.bub_pos());
    const auto removed = calendar::turn;
    REQUIRE_FALSE(g->do_turn());
    REQUIRE(calendar::turn - removed == 5_minutes);
    const auto light = g->m.ambient_light_at(u.bub_pos());
    g->m.invalidate_lightmap_caches();
    g->m.build_map_cache(g->get_levz());
    const auto fresh_light = g->m.ambient_light_at(u.bub_pos());
    REQUIRE(fresh_light < torch_light);
    CHECK(light == Approx(fresh_light));
}
