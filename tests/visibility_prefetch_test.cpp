#include "../src/map/map.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "map/lightmap.h"
#include "map/mapdata.h"
#include "state_helpers.h"
#include "type_id.h"
#include "vehicle/vehicle.h"

#if defined(CATA_SDL)
#    include "../src/compute/compute_backend.h"
#    include "../src/compute/gpu_lm.h"
#    include "../src/compute/gpu_platform.h"
#endif

#include <functional>
#include <string>
#include <vector>

namespace {

struct prefetch_case {
    std::string name;
    time_duration time_of_day;
    std::function<auto(map&, const tripoint_bub_ms&)->void> change;
    bool changes_visibility = true;
};

} // namespace

/// Starts a visibility prefetch, then builds a wall, removes a lamp, moves the player or
/// changes nothing. The next update_visibility_cache must give the same lit levels as a pass
/// started after the change, and must differ from the levels before it when the change is real.
TEST_CASE("visibility_prefetch_matches_fresh_pass_after_change", "[vision]") {
    const auto lamp_offset = point_rel_ms(0, -3);

    const auto cases = std::vector<prefetch_case>{
        {
            .name = "wall built next to the player",
            .time_of_day = 12_hours,
            .change = [&](map& here,
                          const tripoint_bub_ms& p) { here.ter_set(p + point_east, t_brick_wall); },
        },
        {
            .name = "lamp removed at night",
            .time_of_day = 0_hours,
            .change = [&](map& here,
                          const tripoint_bub_ms& p) { here.ter_set(p + lamp_offset, t_floor); },
        },
        {
            .name = "player moved",
            .time_of_day = 12_hours,
            .change = [](map&, const tripoint_bub_ms& p) { g->u.setpos(p + point_rel_ms(5, 0)); },
        },
        {
            .name = "nothing changed",
            .time_of_day = 12_hours,
            .change = [](map&, const tripoint_bub_ms&) {},
            .changes_visibility = false,
        },
    };

    for (const auto& c : cases) {
        DYNAMIC_SECTION(c.name) {
            clear_all_state();
            auto& here = get_map();
            g->place_player(tripoint_bub_ms(60, 60, 0));
            g->u.recalc_sight_limits();
            calendar::turn = calendar::turn_zero + c.time_of_day;
            g->reset_light_level();
            const auto p = g->u.bub_pos();
            const auto z = p.z();
            here.ter_set(p + lamp_offset, t_utility_light);
            here.ter_set(p + lamp_offset + tripoint_above, ter_id("t_flat_roof"));
            here.build_map_cache(z);
            here.update_visibility_cache(z);
            const auto before = here.access_cache(z).visibility_cache;

            here.begin_visibility_prefetch(z);
            c.change(here, p);
            here.build_map_cache(z);
            here.update_visibility_cache(z);
            const auto prefetched = here.access_cache(z).visibility_cache;

            here.update_visibility_cache(z);
            CHECK(prefetched == here.access_cache(z).visibility_cache);
            CHECK((prefetched != before) == c.changes_visibility);
        }
    }
}

#if defined(CATA_SDL)
/// Starts a visibility prefetch with a vehicle camera control at the player and a camera one tile
/// east. On the GPU path the started pass is reused for the same z-level. It is not reused for the
/// level above or after the camera is turned on. The CPU path starts no pass.
TEST_CASE("visibility_prefetch_is_reused_only_for_equal_inputs", "[vision]") {
    clear_all_state();
    auto& here = get_map();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    calendar::turn = calendar::turn_zero + 12_hours;
    g->reset_light_level();
    const auto z = g->u.bub_pos().z();

    auto* const veh = here.add_vehicle(vproto_id("none"), g->u.bub_pos(), 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    const auto camera_mount = tripoint_mnt_veh(1, 0, 0);
    for (const auto mount : {tripoint_mnt_veh::zero(), camera_mount}) {
        REQUIRE(veh->install_part(mount, vpart_id("frame_vertical"), true) >= 0);
    }
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("cam_control"), true) >= 0);
    REQUIRE(veh->install_part(camera_mount, vpart_id("omnicam"), true) >= 0);
    here.add_vehicle_to_cache(veh);
    here.build_map_cache(z, true);
    here.update_visibility_cache(z);

    here.begin_visibility_prefetch(z);
    const auto reused = [&](const int zlev) {
        const auto params = here.gpu_visibility_params(zlev, here.make_visibility_variables(zlev));
        return cata_gpu::adopt_gpu_visibility(cata_gpu::get_device(), params).id != 0;
    };
    const auto gpu = cata_compute::uses_sdl_gpu_compute();
    CHECK(reused(z) == gpu);
    CHECK_FALSE(reused(z + 1));
    veh->camera_on = true;
    CHECK_FALSE(reused(z));
    veh->camera_on = false;
    CHECK(reused(z) == gpu);
}
#endif
