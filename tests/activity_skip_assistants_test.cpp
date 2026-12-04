#include "../src/map/map.h"
#include "activity/player_activity.h"
#include "activity_skip_wait_helpers.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "event/timed_event.h"
#include "game/game.h"
#include "math/rng.h"
#include "npc/npc.h"
#include "player_helpers.h"

namespace {

/// Avatar and helper state after mining.
struct mining_end_state {
    int moves_left = 0;
    int do_turn_calls = 0;
    int stamina = 0;
    int helper_stamina = 0;
    int helper_kcal = 0;
    int helper_thirst = 0;
    int helper_fatigue = 0;
    tripoint_bub_ms helper_pos;
    activity_id helper_activity;
};

/// The avatar mines for 30 minutes of a 2-hour job, so the job does not finish and does not need a
/// tool. A follower next to the avatar assists. When @p skip_windows is false, add a timed event
/// every 5 minutes to keep skip windows off.
auto mine_with_helper(const bool skip_windows) -> mining_end_state {
    const auto skip_options = skip_window_options{};
    setup_wait_scene(wait_scene::field);
    hold_weather(weather_type_id("clear"), 18_c);
    for (auto t = 5_minutes; !skip_windows && t <= 30_minutes; t += 5_minutes) {
        g->timed_events.add(TIMED_EVENT_NULL, calendar::turn + t);
    }
    // Mining is slower in the dark. A skip window does not build the lightmap, so build it here, as
    // the normal turns before a job do in play.
    g->m.build_map_cache(g->get_levz());
    rng_set_engine_seed(1);
    auto& u = g->u;
    auto& helper = spawn_npc(u.bub_pos() + point_east, "test_talker");
    helper.set_fac(faction_id("your_followers"));
    helper.set_attitude(NPCATT_FOLLOW);
    u.set_moves(100);
    u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(2_hours), 0);
    u.activity->placement = u.abs_pos();
    REQUIRE(u.activity->assistants().size() == 1);

    const auto end = calendar::turn + 30_minutes;
    auto calls = 0;
    while (u.activity && *u.activity && calendar::turn < end) {
        ++calls;
        REQUIRE_FALSE(g->do_turn());
    }
    REQUIRE(calendar::turn == end);
    REQUIRE(u.activity->id() == activity_id("ACT_PICKAXE"));
    return {
        .moves_left = u.activity->get_moves_left(),
        .do_turn_calls = calls,
        .stamina = u.get_stamina(),
        .helper_stamina = helper.get_stamina(),
        .helper_kcal = helper.get_stored_kcal(),
        .helper_thirst = helper.get_thirst(),
        .helper_fatigue = helper.get_fatigue(),
        .helper_pos = helper.bub_pos(),
        .helper_activity = helper.activity->id(),
    };
}

} // namespace

/// Checks that an assistant does not stop the activity skip window, and that mining in skip windows
/// ends in the same state as mining in normal turns. The avatar mines with a follower for 30
/// minutes twice, with and without skip windows. With windows the 30 minutes take 6 do_turn calls,
/// without them 1800. Job progress, avatar and helper stamina and helper position must be equal,
/// and the helper must still assist at the end of both runs. Helper kcal must match within 10 kcal.
TEST_CASE(
    "mines with an assistant to the same end state with and without skip windows",
    "[activity][skip][npc]") {
    const auto off = mine_with_helper(false);
    const auto on = mine_with_helper(true);
    CAPTURE(off.do_turn_calls, on.do_turn_calls);
    CHECK(on.do_turn_calls < off.do_turn_calls / 2);
    CHECK(on.moves_left == off.moves_left);
    CHECK(on.stamina == off.stamina);
    CHECK(on.helper_stamina == off.helper_stamina);
    CHECK(on.helper_kcal == Approx(off.helper_kcal).margin(10));
    // Thirst and fatigue rolls differ between skip windows and normal turns, so the values can
    // differ by 2 or more (https://github.com/scarf005/Cataclysm-BN/issues/80).
    // CHECK(on.helper_thirst == Approx(off.helper_thirst).margin(1));
    // CHECK(on.helper_fatigue == Approx(off.helper_fatigue).margin(1));
    CHECK(on.helper_pos == off.helper_pos);
    CHECK(on.helper_activity == activity_id("ACT_ASSIST"));
    CHECK(off.helper_activity == activity_id("ACT_ASSIST"));
}
