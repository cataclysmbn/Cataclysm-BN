#if defined(TILES)

#    include "cata_tiles.h"
#    include "cata_utility.h"
#    include "catch/catch.hpp"
#    include "debug_log_capture.h"
#    include "sdl/overlay_ordering.h"
#    include "sdltiles.h"
#    include "tile_helpers.h"

#    include <map>
#    include <string>
#    include <utility>

/// Checks that a failed tileset load keeps the mutation overlay ordering. The tileset loaded before
/// stays in use after a failed load, so its ordering must stay too. Sets the ordering to
/// {"test_overlay": 7}, then force-loads the missing tileset "test_missing_tileset" into the main
/// tile context. The load throws, and the ordering is unchanged.
TEST_CASE("failed_tileset_load_keeps_the_mutation_overlay_ordering", "[tiles]") {
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    if (!fixture.valid()) {
        WARN("skipped: this environment cannot set up a headless tile context");
        return;
    }
    const auto ordering = std::map<std::string, int>{{"test_overlay", 7}};
    const auto saved = std::exchange(tileset_mutation_overlay_ordering, ordering);
    const auto restore = on_out_of_scope([&] { tileset_mutation_overlay_ordering = saved; });
    // The load logs an error about the missing tileset, which would fail the run.
    capture_debug_errors_during([] {
        CHECK_THROWS(tilecontext->load_tileset(
            "test_missing_tileset", {}, /*precheck=*/false, /*force=*/true));
    });
    CHECK(tileset_mutation_overlay_ordering == ordering);
}

#endif // TILES
