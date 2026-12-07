#include "../src/map/submap_walkability.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game_constants.h"
#include "map/mapdata.h"
#include "math/point.h"
#include "type_id.h"

#include <array>
#include <memory>

namespace {

auto make_dirt_submap() -> std::unique_ptr<submap> {
    auto sm = std::make_unique<submap>(tripoint_abs_sm::zero(), dimension_id());
    for (int y = 0; y < SEEY; ++y) {
        for (int x = 0; x < SEEX; ++x) { sm->set_ter(point_sm_ms(x, y), ter_id("t_dirt")); }
    }
    return sm;
}

} // namespace

TEST_CASE("sealed boundaries block horde crossing", "[submap_walkability]") {
    const auto west = make_dirt_submap();
    const auto east = make_dirt_submap();
    for (int y = 0; y < SEEY; ++y) { east->set_ter(point_sm_ms(0, y), ter_id("t_wall_wood")); }
    const auto crossable = [&] {
        const auto eastward = submap_walkability::crossable_boundary(*west, *east, point(1, 0));
        CHECK(submap_walkability::crossable_boundary(*east, *west, point(-1, 0)) == eastward);
        return eastward;
    };
    CHECK_FALSE(crossable());
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_c"));
    CHECK_FALSE(crossable());
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_o"));
    CHECK(crossable());
    east->set_furn(point_sm_ms(0, 5), furn_id("f_air_conditioner"));
    CHECK_FALSE(crossable());
}

/// A per-submap flood fill would enter this compound through its internal submap borders.
TEST_CASE("a compound straddling submaps is unreachable", "[submap_walkability]") {
    const auto submaps = std::array{make_dirt_submap(), make_dirt_submap(), make_dirt_submap()};
    const auto set_tile = [&](const int x, const int y, const char* const ter) {
        submaps[x / SEEX]->set_ter(point_sm_ms(x % SEEX, y), ter_id(ter));
    };
    for (int x = 7; x <= 28; ++x) {
        set_tile(x, 2, "t_wall_wood");
        set_tile(x, 9, "t_wall_wood");
    }
    for (int y = 3; y <= 8; ++y) {
        set_tile(7, y, "t_wall_wood");
        set_tile(28, y, "t_wall_wood");
    }
    const auto courtyard_reached = [&] {
        return submap_walkability::reachable_from_grid_edge(
                   [&](const tripoint_abs_sm& p) -> const submap* { return submaps[p.x()].get(); },
                   tripoint_abs_sm::zero(), point(3, 1))
            .at(point(1, 0))
            .test(5 * SEEX + 4);
    };

    CHECK_FALSE(courtyard_reached());
    set_tile(15, 2, "t_dirt");
    CHECK(courtyard_reached());
}
