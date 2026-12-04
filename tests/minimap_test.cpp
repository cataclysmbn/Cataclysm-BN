#include "../src/overmap/overmapbuffer.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "platform/cursesdef.h"
#include "platform/cursesport.h"
#include "state_helpers.h"
#include "ui/panels.h"

#if defined(TILES) || defined(_WIN32)

/// Check that draw_overmap_chunk draws the auto-travel route (Character::omt_path) like the
/// overmap. omt_path lists the destination first and the player last. The route has 2 tiles east,
/// 1 tile south one z-level up, and a ramp 1 tile west at z+1 and z+0. Draw a 7x7 minimap with
/// the player in the center cell (3, 3). Expect "!" at (4, 3) and (5, 3), "^" at (3, 4), and "!"
/// at (2, 3) from the ramp entry nearest the player.
TEST_CASE("draws auto-travel route on sidebar location map", "[minimap]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto center = you.abs_omt_pos();
    for (int x = -3; x <= 3; x++) {
        for (int y = -3; y <= 3; y++) { ACTIVE_OVERMAP_BUFFER.set_seen(center + point(x, y)); }
    }
    you.omt_path =
        {center + point(2, 0), center + point(1, 0), center + tripoint(0, 1, 1),
         center + tripoint(-1, 0, 1), center + point(-1, 0)};
    const auto w = catacurses::newwin(7, 7, point_zero);
    overmap_ui::draw_overmap_chunk(w, you, center, point(-1, -1), 7, 7);
    you.omt_path.clear();

    const auto cell = [&](point p) {
        return w.get<cata_cursesport::WINDOW>()->line[p.y].chars[p.x].ch;
    };
    CHECK(cell(point(4, 3)) == "!");
    CHECK(cell(point(5, 3)) == "!");
    CHECK(cell(point(3, 4)) == "^");
    CHECK(cell(point(2, 3)) == "!");
}

#endif
