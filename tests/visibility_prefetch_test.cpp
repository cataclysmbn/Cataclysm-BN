#include "../src/map/map.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "game/calendar.h"
#include "game/game.h"
#include "map/lightmap.h"
#include "map/mapdata.h"
#include "map_helpers.h"
#include "monster/monattack.h"
#include "monster/monster.h"
#include "state_helpers.h"
#include "utils/type_id.h"
#include "vehicle/vehicle.h"

#if defined(CATA_SDL)
#    include "../src/compute/compute_backend.h"
#    include "../src/compute/gpu_lm.h"
#    include "../src/compute/gpu_platform.h"
#endif

#include <functional>
#include <ranges>
#include <string>
#include <vector>

namespace {

struct prefetch_case {
    std::string name;
    time_duration time_of_day;
    std::function<auto(map&, const tripoint_bub_ms&)->void> setup =
        [](map&, const tripoint_bub_ms&) {};
    std::function<auto(map&, const tripoint_bub_ms&)->void> change;
    bool changes_visibility = true;
};

} // namespace

/// Starts a visibility prefetch, then changes what the player sees. game::do_turn starts the
/// prefetch before monsters and NPCs move, and a change from their turn must not leave a stale
/// view. Each case makes one change: build a wall, remove a lamp, move the player, or change
/// nothing. The monster cases call the monster functions that a monster turn calls:
/// 1. A hulk 2 tiles east bashes open the door between it and the player.
/// 2. A monster with light 25, 20 tiles east and out of the lamp light, walks 5 tiles further
/// east at night.
/// 3. A hulk 1 tile east smashes the player, who flies west.
/// 4. A smoker zombie 2 tiles east emits smoke.
/// The next update_visibility_cache must give the same lit levels as a pass started after the
/// change. It must differ from the levels before the change when the change is real.
TEST_CASE("visibility_prefetch_matches_fresh_pass_after_change", "[vision]") {
    const auto lamp_offset = point_rel_ms(0, -3);
    const auto two_east = point_rel_ms(2, 0);
    const auto twenty_east = point_rel_ms(20, 0);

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
            .name = "monster bashed a door open next to the player",
            .time_of_day = 12_hours,
            .setup =
                [&](map& here, const tripoint_bub_ms& p) {
                    here.ter_set(p + point_east, t_door_c);
                    spawn_test_monster("mon_zombie_hulk", p + two_east);
                },
            .change =
                [&](map& here, const tripoint_bub_ms& p) {
                    auto& hulk = *g->critter_at<monster>(p + two_east);
                    for (auto i = 0; i < 100 && here.ter(p + point_east) == t_door_c; ++i) {
                        hulk.bash_at(p + point_east);
                    }
                    REQUIRE(here.ter(p + point_east) != t_door_c);
                },
        },
        {
            .name = "glowing monster walked away at night",
            .time_of_day = 0_hours,
            .setup =
                [&](map&, const tripoint_bub_ms& p) {
                    spawn_test_monster("mon_test_glowing", p + twenty_east);
                },
            .change =
                [&](map&, const tripoint_bub_ms& p) {
                    auto& glowing = *g->critter_at<monster>(p + twenty_east);
                    for (const auto x : std::views::iota(21, 26)) {
                        REQUIRE(glowing.move_to(p + point_rel_ms(x, 0)));
                    }
                },
        },
        {
            .name = "monster flung the player",
            .time_of_day = 12_hours,
            .setup =
                [](map&, const tripoint_bub_ms& p) {
                    spawn_test_monster("mon_zombie_hulk", p + point_east);
                },
            .change =
                [](map&, const tripoint_bub_ms& p) {
                    auto& hulk = *g->critter_at<monster>(p + point_east);
                    hulk.set_dest(p);
                    // The player can dodge a smash, so try up to 20 times. A smash costs 400
                    // moves, and a hulk without moves does not smash.
                    for (auto i = 0; i < 20 && g->u.bub_pos() == p; ++i) {
                        hulk.set_moves(100);
                        mattack::smash(&hulk);
                    }
                    REQUIRE(g->u.bub_pos() != p);
                },
        },
        {
            .name = "monster emitted smoke",
            .time_of_day = 12_hours,
            .setup =
                [&](map&, const tripoint_bub_ms& p) {
                    spawn_test_monster("mon_zombie_smoker", p + two_east);
                },
            .change =
                [&](map&, const tripoint_bub_ms& p) {
                    g->critter_at<monster>(p + two_east)->process_turn();
                },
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
            c.setup(here, p);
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
