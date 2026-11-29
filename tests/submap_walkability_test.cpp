#include "../src/map/submap_walkability.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game_constants.h"
#include "map/mapdata.h"
#include "point.h"
#include "type_id.h"

#include <memory>

namespace {

/// Creates a bare submap covered in walkable dirt; tests punch obstacles into it.
auto make_dirt_submap() -> std::unique_ptr<submap> {
    auto sm = std::make_unique<submap>(tripoint_abs_sm::zero(), dimension_id());
    for (int y = 0; y < SEEY; ++y) {
        for (int x = 0; x < SEEX; ++x) { sm->set_ter(point_sm_ms(x, y), ter_id("t_dirt")); }
    }
    return sm;
}

/// Marks every tile of a submap row or column as a wooden wall.
auto wall_column(submap& sm, const int x) -> void {
    for (int y = 0; y < SEEY; ++y) { sm.set_ter(point_sm_ms(x, y), ter_id("t_wall_wood")); }
}

auto wall_row(submap& sm, const int y) -> void {
    for (int x = 0; x < SEEX; ++x) { sm.set_ter(point_sm_ms(x, y), ter_id("t_wall_wood")); }
}

auto idx(const point_sm_ms& p) -> std::size_t { return p.y() * SEEX + p.x(); }

} // namespace

/// A horde blob must treat walls and blocking furniture as impassable at tile
/// level, mirroring map::move_cost_ter_furn, so blob movement and spawning
/// cannot route population through solid obstacles.
TEST_CASE("tile_walkable matches terrain and furniture passability", "[submap_walkability]") {
    auto sm = make_dirt_submap();
    CHECK(submap_walkability::tile_walkable(*sm, point_sm_ms(0, 0)));
    sm->set_ter(point_sm_ms(0, 0), ter_id("t_wall_wood"));
    CHECK_FALSE(submap_walkability::tile_walkable(*sm, point_sm_ms(0, 0)));
    // Furniture with a negative move cost modifier blocks like map::move_cost_ter_furn.
    sm->set_ter(point_sm_ms(0, 0), ter_id("t_dirt"));
    sm->set_furn(point_sm_ms(0, 0), furn_id("f_air_conditioner"));
    CHECK_FALSE(submap_walkability::tile_walkable(*sm, point_sm_ms(0, 0)));
}

/// Blob movement crosses submap boundaries only through an open tile pair, so
/// a sealed boundary stops a horde like it would stop a monster walking into
/// it; a single gap is enough to let the horde through.
TEST_CASE("sealed boundaries block horde blob crossing", "[submap_walkability]") {
    auto west = make_dirt_submap();
    auto east = make_dirt_submap();
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    wall_column(*east, 0);
    CHECK_FALSE(submap_walkability::crossable_vertical_boundary(*west, *east));

    east->set_ter(point_sm_ms(0, 5), ter_id("t_dirt"));
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    // Closed doors block too: basic zombies cannot open doors, and neither
    // can a horde blob.
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_c"));
    CHECK_FALSE(submap_walkability::crossable_vertical_boundary(*west, *east));
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_o"));
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    auto north = make_dirt_submap();
    auto south = make_dirt_submap();
    CHECK(submap_walkability::crossable_horizontal_boundary(*north, *south));
    wall_row(*south, 0);
    CHECK_FALSE(submap_walkability::crossable_horizontal_boundary(*north, *south));
}

/// Horde population may only materialize on tiles connected to the submap
/// boundary, so it cannot appear inside wall-sealed pockets such as a
/// player-built compound; a gap in the wall opens the pocket back up.
TEST_CASE("perimeter reachability seals off walled pockets", "[submap_walkability]") {
    auto sm = make_dirt_submap();
    const auto pocket = point_sm_ms(6, 6);
    for (int x = 4; x <= 8; ++x) {
        sm->set_ter(point_sm_ms(x, 4), ter_id("t_wall_wood"));
        sm->set_ter(point_sm_ms(x, 8), ter_id("t_wall_wood"));
    }
    for (int y = 4; y <= 8; ++y) {
        sm->set_ter(point_sm_ms(4, y), ter_id("t_wall_wood"));
        sm->set_ter(point_sm_ms(8, y), ter_id("t_wall_wood"));
    }

    const auto reach = submap_walkability::perimeter_reachable(*sm, {});
    CHECK(reach.test(idx(point_sm_ms(0, 0))));
    CHECK(reach.test(idx(point_sm_ms(SEEX - 1, SEEY - 1))));
    CHECK_FALSE(reach.test(idx(pocket)));

    // A closed door keeps the pocket sealed, an open door opens it back up.
    sm->set_ter(point_sm_ms(6, 4), ter_id("t_door_c"));
    CHECK_FALSE(submap_walkability::perimeter_reachable(*sm, {}).test(idx(pocket)));
    sm->set_ter(point_sm_ms(6, 4), ter_id("t_door_o"));
    CHECK(submap_walkability::perimeter_reachable(*sm, {}).test(idx(pocket)));
}

/// Reachability is seeded from open boundary tile pairs with the neighboring
/// submaps, so a submap whose whole boundary is sealed off by the neighbors'
/// walls is itself sealed, and one open pair reconnects it.
TEST_CASE("perimeter reachability respects neighboring submap edges", "[submap_walkability]") {
    auto sm = make_dirt_submap();
    auto west = make_dirt_submap();
    auto east = make_dirt_submap();
    auto north = make_dirt_submap();
    auto south = make_dirt_submap();

    // Wall the neighbors' facing edges so every boundary pair is sealed.
    wall_column(*west, SEEX - 1);
    wall_column(*east, 0);
    wall_row(*north, SEEY - 1);
    wall_row(*south, 0);
    const submap_walkability::reachability_neighbors sealed = {
        .west = west.get(),
        .east = east.get(),
        .north = north.get(),
        .south = south.get(),
    };
    CHECK(submap_walkability::perimeter_reachable(*sm, sealed).none());

    // One open pair across the east boundary reconnects the whole submap.
    east->set_ter(point_sm_ms(0, 5), ter_id("t_dirt"));
    const auto reach = submap_walkability::perimeter_reachable(*sm, sealed);
    CHECK(reach.test(idx(point_sm_ms(SEEX - 1, 5))));
    CHECK(reach.test(idx(point_sm_ms(0, 0))));

    // A missing neighbor is permissive: without the east submap the seeds on
    // the east edge open regardless.
    const submap_walkability::reachability_neighbors no_east = {
        .west = west.get(),
        .north = north.get(),
        .south = south.get(),
    };
    CHECK(
        submap_walkability::perimeter_reachable(*sm, no_east).test(idx(point_sm_ms(SEEX - 1, 5))));
}
