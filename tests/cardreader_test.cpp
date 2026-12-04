#include "../src/map/map.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "iexamine.h"
#include "map/mapdata.h"
#include "map_helpers.h"
#include "state_helpers.h"

// Same shape as lab_security_z0N: a column of 7 locked doors ending next to the reader.
// Only the 3 doors closest to the reader are within radius 3 of it.
TEST_CASE("card reader unlocks the whole connected door line", "[iexamine][cardreader]") {
    clear_all_state();
    map& here = get_map();
    const tripoint_bub_ms reader{60, 60, 0};
    here.ter_set(reader, t_card_science);
    for (int dy = 1; dy <= 7; ++dy) {
        here.ter_set(reader + tripoint_rel_ms{0, -dy, 0}, t_door_metal_locked);
    }
    // A locked door that touches the line only diagonally is not part of it.
    const tripoint_bub_ms diagonal = reader + tripoint_rel_ms{1, -8, 0};
    here.ter_set(diagonal, t_door_metal_locked);

    CHECK(iexamine::unlock_connected_metal_doors(here, reader));
    for (int dy = 1; dy <= 7; ++dy) {
        CHECK(here.ter(reader + tripoint_rel_ms{0, -dy, 0}) == t_door_metal_c);
    }
    CHECK(here.ter(diagonal) == t_door_metal_locked);

    // Nothing left to unlock near the reader.
    CHECK_FALSE(iexamine::unlock_connected_metal_doors(here, reader));
}
