#include "../src/map/horde_spawning.h"
#include "calendar.h"
#include "catch/catch.hpp"

/// After the reality bubble shrinks, its edge monsters are despawned into the
/// overmap and become horde population. Without suppression they would
/// immediately re-funnel into the bubble when it regrows and reappear right at
/// the new edge, so on_bubble_shrank() suppresses funnel spawning for a while;
/// tests can override the deadline.
TEST_CASE("horde funnel spawning is suppressed after a bubble shrink", "[horde_spawn]") {
    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::on_bubble_shrank();
    CHECK(horde_spawning::suppressed());

    // Deadline reached: spawning resumes.
    horde_spawning::set_suppressed_until(calendar::turn);
    CHECK_FALSE(horde_spawning::suppressed());

    horde_spawning::set_suppressed_until(std::nullopt);
    CHECK_FALSE(horde_spawning::suppressed());
}
