#include "../src/map/map.h"
#include "../src/overmap/omdata.h"
#include "../src/overmap/overmapbuffer.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "game/computer.h"
#include "game/mission.h"
#include "math/coordinates.h"
#include "state_helpers.h"
#include "utils/type_id.h"

namespace {

auto count_computers(map& m, const int z) -> int {
    auto count = 0;
    for (const tripoint_bub_ms& p : m.points_on_zlevel(z)) {
        if (m.computer_at(p) != nullptr) { count++; }
    }
    return count;
}

} // namespace

/// Checks that the "Download Workstation Data" mission puts its consoles on the lab's first
/// basement floor. The avatar stands on the surface, and one lab tile exists at z=-1, 4 overmap
/// tiles away, just outside the loaded map. The test removes every other lab within 8 tiles of it,
/// so no lab is closer to the avatar. The surface above the lab is a field, so any computer at z=0
/// is a misplaced mission console.
TEST_CASE("lab_console_mission_places_consoles_underground", "[mission]") {
    clear_all_state();
    const auto& u = get_avatar();
    REQUIRE(u.abs_omt_pos().z() == 0);

    const auto lab = tripoint_abs_omt(u.abs_omt_pos().xy() + point(4, 0), -1);
    auto find_params = omt_find_params{};
    find_params.types.emplace_back("lab", ot_match_type::type);
    find_params.search_range = {0, 8};
    find_params.search_layers = std::nullopt;
    for (const tripoint_abs_omt& p : ACTIVE_OVERMAP_BUFFER.find_all(lab, find_params)) {
        ACTIVE_OVERMAP_BUFFER.ter_set(p, oter_id("empty_rock"));
    }
    ACTIVE_OVERMAP_BUFFER.ter_set(lab, oter_id("lab"));
    ACTIVE_OVERMAP_BUFFER.ter_set(tripoint_abs_omt(lab.xy(), 0), oter_id("field"));

    auto* const miss =
        mission::reserve_new(mission_type_id("MISSION_SCIENCE_REP_2"), character_id());
    REQUIRE(miss != nullptr);
    mission_start::create_lab_console(miss);

    auto compmap = map(2);
    compmap.load(project_to<coords::sm>(lab.xy()), false);
    CHECK(count_computers(compmap, -1) > 0);
    CHECK(count_computers(compmap, 0) == 0);
}
