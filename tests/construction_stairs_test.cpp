#include "avatar.h"
#include "catch/catch.hpp"
#include "construction.h"
#include "construction_partial.h"
#include "coordinates.h"
#include "map/map.h"
#include "map/mapdata.h"
#include "state_helpers.h"
#include "type_id.h"

#include <memory>
#include <string>

/// Mining stairs up must change and check the level above, and leave the level below alone.
TEST_CASE("mining_stairs_up_uses_the_level_above", "[construction]") {
    clear_all_state();
    auto& here = get_map();
    auto& who = get_avatar();
    const auto pos = who.bub_pos() + point_east;
    const auto above = pos + tripoint_rel_ms::above();
    const auto below = pos + tripoint_rel_ms::below();
    const auto rock = ter_str_id("t_rock");
    const auto mine_up = [&](const std::string& ter_above, const std::string& ter_below) {
        here.ter_set(pos, rock);
        here.ter_set(above, ter_str_id(ter_above));
        here.ter_set(below, ter_str_id(ter_below));
        auto pc = std::make_unique<partial_con>(pos, here.get_bound_dimension());
        pc->id = construction_str_id("constr_mine_upstair").id();
        here.partial_con_set(pos, std::move(pc));
        auto target = bub_to_abs(pos);
        complete_construction(who, target);
    };

    SECTION("stairs connect to the level above") {
        mine_up("t_rock", "t_rock");
        CHECK(here.ter(pos) == ter_str_id("t_stairs_up"));
        CHECK(here.ter(above) == ter_str_id("t_stairs_down"));
        CHECK(here.ter(below) == rock);
    }

    SECTION("lava or water above stops the work") {
        const auto* const danger = GENERATE("t_lava", "t_water_dp");
        CAPTURE(danger);
        mine_up(danger, "t_rock");
        CHECK(here.ter(pos) == ter_str_id("t_rock_floor"));
        CHECK(here.ter(above) == ter_str_id(danger));
        CHECK(here.ter(below) == rock);
    }

    SECTION("lava below does not matter") {
        mine_up("t_rock", "t_lava");
        CHECK(here.ter(pos) == ter_str_id("t_stairs_up"));
        CHECK(here.ter(above) == ter_str_id("t_stairs_down"));
        CHECK(here.ter(below) == ter_str_id("t_lava"));
    }
    clear_all_state();
}
