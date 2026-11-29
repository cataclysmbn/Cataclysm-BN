#include "activity_skip_wait_helpers.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "npc.h"
#include "player_activity.h"
#include "player_helpers.h"

namespace {

/// Mines for 30 minutes, with or without a follower next to the avatar. Returns do_turn calls per
/// calendar turn: about 1 when no skip window runs, far below 1 when one runs.
auto pickaxe_calls_per_turn(const bool with_assistant) -> double {
    setup_wait_scene(wait_scene::field);
    auto& u = g->u;
    if (with_assistant) {
        auto& helper = spawn_npc(u.bub_pos() + point_east, "test_talker");
        helper.set_fac(faction_id("your_followers"));
        helper.set_attitude(NPCATT_FOLLOW);
    }
    u.set_moves(100);
    u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(30_minutes), 0);
    u.activity->placement = u.abs_pos();
    REQUIRE(u.activity->assistants().size() == (with_assistant ? 1u : 0u));

    const auto start = calendar::turn;
    auto calls = 0;
    while (u.activity && *u.activity && calendar::turn < start + 30_minutes) {
        ++calls;
        REQUIRE_FALSE(g->do_turn());
    }
    return static_cast<double>(calls) / std::max(1, to_turns<int>(calendar::turn - start));
}

} // namespace

/// Checks that an assistant turns off the activity skip window. can_activity_fixed_window_skip logs
/// "Assistants prevent time skip" but has no `return false`. Mining alone must run less than 0.5
/// do_turn calls per turn. Mining with a follower in reach must run more than 0.9.
TEST_CASE("activity skip window stays off while an assistant helps", "[activity][skip][npc]") {
    const auto skip_options = skip_window_options{};
    CHECK(pickaxe_calls_per_turn(false) < 0.5);
    CHECK(pickaxe_calls_per_turn(true) > 0.9);
}
