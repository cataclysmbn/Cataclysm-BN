#include "../src/map/horde_spawning.h"
#include "../src/map/map.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "game_constants.h"
#include "mongroup.h"
#include "monster.h"
#include "overmap/overmapbuffer.h"
#include "state_helpers.h"

#include <algorithm>

/// After the reality bubble shrinks, its edge monsters are despawned into the
/// overmap and become horde population. Without suppression they would
/// immediately re-funnel into the bubble when it regrows and reappear right at
/// the new edge, so on_bubble_resized() suppresses funnel spawning for a while;
/// tests can override the deadline.
TEST_CASE("horde funnel spawning is suppressed after a bubble shrink", "[horde_spawn]") {
    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::on_bubble_resized();
    CHECK(horde_spawning::suppressed());

    // Deadline reached: spawning resumes.
    horde_spawning::set_suppressed_until(calendar::turn);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());
}

/// A long activity outlasts the suppression started by its bubble shrink, so the
/// regrow must restart it. Shrinks the bubble, moves the clock past the first
/// deadline, then regrows and checks that hordes are suppressed again.
TEST_CASE("horde funnel spawning is suppressed again when the bubble regrows", "[horde_spawn]") {
    clear_all_state();
    const auto old_turn = calendar::turn;
    const auto old_size = g_reality_bubble_size;

    g->resize_reality_bubble_to(old_size - 1);
    CHECK(horde_spawning::suppressed());
    calendar::turn += 1_hours;
    CHECK_FALSE(horde_spawning::suppressed());

    g->resize_reality_bubble_to(old_size);
    CHECK(horde_spawning::suppressed());

    calendar::turn = old_turn;
    clear_all_state();
}
