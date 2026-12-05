#include "../src/map/submap_walkability.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game_constants.h"
#include "map/mapdata.h"
#include "math/point.h"
#include "type_id.h"

#include <map>
#include <memory>

namespace {

/// Creates a bare submap covered in walkable dirt; tests punch obstacles into it.
auto make_dirt_submap(const tripoint_abs_sm& abs_pos) -> std::unique_ptr<submap> {
    auto sm = std::make_unique<submap>(abs_pos, dimension_id());
    for (int y = 0; y < SEEY; ++y) {
        for (int x = 0; x < SEEX; ++x) { sm->set_ter(point_sm_ms(x, y), ter_id("t_dirt")); }
    }
    return sm;
}

auto idx(const point_sm_ms& p) -> std::size_t { return p.y() * SEEX + p.x(); }

/// Grid lookup backed by owned submaps; positions absent from the map behave
/// like submaps missing from memory (nullptr -> treated as open).
class test_grid {
public:
    auto add(const tripoint_abs_sm& abs_pos) -> submap& {
        submaps.emplace(abs_pos, make_dirt_submap(abs_pos));
        return *submaps.at(abs_pos);
    }

    auto lookup() -> submap_walkability::submap_lookup {
        return [this](const tripoint_abs_sm& p) -> const submap* {
            const auto it = submaps.find(p);
            return it == submaps.end() ? nullptr : it->second.get();
        };
    }

private:
    std::map<tripoint_abs_sm, std::unique_ptr<submap>> submaps;
};

} // namespace

/// A horde blob must treat walls and blocking furniture as impassable at tile
/// level, mirroring map::move_cost_ter_furn, so blob movement and spawning
/// cannot route population through solid obstacles.
TEST_CASE("tile_walkable matches terrain and furniture passability", "[submap_walkability]") {
    auto sm = make_dirt_submap(tripoint_abs_sm::zero());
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
    auto west = make_dirt_submap(tripoint_abs_sm::zero());
    auto east = make_dirt_submap(tripoint_abs_sm::zero());
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    for (int y = 0; y < SEEY; ++y) { east->set_ter(point_sm_ms(0, y), ter_id("t_wall_wood")); }
    CHECK_FALSE(submap_walkability::crossable_vertical_boundary(*west, *east));

    east->set_ter(point_sm_ms(0, 5), ter_id("t_dirt"));
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    // Closed doors block too: basic zombies cannot open doors, and neither
    // can a horde blob.
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_c"));
    CHECK_FALSE(submap_walkability::crossable_vertical_boundary(*west, *east));
    east->set_ter(point_sm_ms(0, 5), ter_id("t_door_o"));
    CHECK(submap_walkability::crossable_vertical_boundary(*west, *east));

    auto north = make_dirt_submap(tripoint_abs_sm::zero());
    auto south = make_dirt_submap(tripoint_abs_sm::zero());
    CHECK(submap_walkability::crossable_horizontal_boundary(*north, *south));
    for (int x = 0; x < SEEX; ++x) { south->set_ter(point_sm_ms(x, 0), ter_id("t_wall_wood")); }
    CHECK_FALSE(submap_walkability::crossable_horizontal_boundary(*north, *south));
}

/// Horde population may only materialize on tiles connected to the outside of
/// the loaded grid, so it cannot appear inside a walled compound.  The
/// compound here straddles three submaps - a per-submap flood fill would treat
/// its interior boundary pairs as perimeter and flood the courtyard.
TEST_CASE(
    "grid reachability seals off a compound straddling submap boundaries", "[submap_walkability]") {
    test_grid grid;
    for (int sx = 0; sx < 3; ++sx) { grid.add(tripoint_abs_sm(sx, 0, 0)); }

    // Compound ring in whole-grid tile coordinates: interior x in [8, 27],
    // y in [3, 8], walls on the surrounding rows/columns.  The ring crosses
    // the submap boundaries at x == 12 and x == 24.
    const auto set_tile = [&](const int gx, const int gy, const ter_id& ter) {
        const int sx = gx / SEEX;
        const int sy = gy / SEEY;
        const auto abs_pos = tripoint_abs_sm(sx, sy, 0);
        const_cast<submap*>(grid.lookup()(abs_pos))
            ->set_ter(point_sm_ms(gx % SEEX, gy % SEEY), ter);
    };
    for (int gx = 7; gx <= 28; ++gx) {
        set_tile(gx, 2, ter_id("t_wall_wood"));
        set_tile(gx, 9, ter_id("t_wall_wood"));
    }
    for (int gy = 3; gy <= 8; ++gy) {
        set_tile(7, gy, ter_id("t_wall_wood"));
        set_tile(28, gy, ter_id("t_wall_wood"));
    }

    const auto reach = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(3, 1));

    // Outside the compound: reachable, in all three submaps.
    CHECK(reach.at(point(0, 0)).test(idx(point_sm_ms(0, 0))));
    CHECK(reach.at(point(1, 0)).test(idx(point_sm_ms(0, 1))));
    CHECK(reach.at(point(2, 0)).test(idx(point_sm_ms(SEEX - 1, SEEY - 1))));

    // Interior courtyard: unreachable on both sides of each submap boundary.
    CHECK_FALSE(reach.at(point(0, 0)).test(idx(point_sm_ms(10, 5))));
    CHECK_FALSE(reach.at(point(1, 0)).test(idx(point_sm_ms(4, 5))));
    CHECK_FALSE(reach.at(point(2, 0)).test(idx(point_sm_ms(3, 4))));

    // A gap in the wall opens the courtyard back up, across submaps.
    set_tile(15, 2, ter_id("t_dirt"));
    const auto opened = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(3, 1));
    CHECK(opened.at(point(0, 0)).test(idx(point_sm_ms(10, 5))));
    CHECK(opened.at(point(1, 0)).test(idx(point_sm_ms(4, 5))));
    CHECK(opened.at(point(2, 0)).test(idx(point_sm_ms(3, 4))));

    // A closed door keeps it sealed, an open door opens it.
    set_tile(15, 2, ter_id("t_door_c"));
    CHECK_FALSE(
        submap_walkability::reachable_from_grid_edge(
            grid.lookup(), tripoint_abs_sm::zero(), point(3, 1))
            .at(point(1, 0))
            .test(idx(point_sm_ms(4, 5))));
    set_tile(15, 2, ter_id("t_door_o"));
    CHECK(
        submap_walkability::reachable_from_grid_edge(
            grid.lookup(), tripoint_abs_sm::zero(), point(3, 1))
            .at(point(1, 0))
            .test(idx(point_sm_ms(4, 5))));
}

/// Seeding happens on the grid's outer boundary: a wall standing on that
/// boundary does not leak the area behind it, because the blob cannot reach
/// through a wall without smashing it.
TEST_CASE("grid reachability does not seed through boundary walls", "[submap_walkability]") {
    test_grid grid;
    auto& sm = grid.add(tripoint_abs_sm::zero());

    // Wall the whole submap perimeter so every boundary tile is sealed.
    for (int x = 0; x < SEEX; ++x) {
        sm.set_ter(point_sm_ms(x, 0), ter_id("t_wall_wood"));
        sm.set_ter(point_sm_ms(x, SEEY - 1), ter_id("t_wall_wood"));
    }
    for (int y = 0; y < SEEY; ++y) {
        sm.set_ter(point_sm_ms(0, y), ter_id("t_wall_wood"));
        sm.set_ter(point_sm_ms(SEEX - 1, y), ter_id("t_wall_wood"));
    }
    const auto sealed = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(1, 1));
    CHECK(sealed.at(point(0, 0)).none());

    // One gap in the boundary wall reconnects the submap.
    sm.set_ter(point_sm_ms(5, 0), ter_id("t_dirt"));
    const auto opened = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(1, 1));
    CHECK(opened.at(point(0, 0)).test(idx(point_sm_ms(5, 1))));
    CHECK(opened.at(point(0, 0)).test(idx(point_sm_ms(SEEX - 2, SEEY - 2))));
}

/// Submaps missing from memory are treated as open: a pocket adjacent to one
/// is not considered sealed, matching the permissive treatment of unexplored
/// terrain.
TEST_CASE("grid reachability treats missing submaps as open", "[submap_walkability]") {
    test_grid grid;
    auto& west = grid.add(tripoint_abs_sm::zero());
    // No submap registered at (1, 0, 0): the lookup returns nullptr there.

    // Seal the west submap off from the grid boundary except toward the
    // missing neighbor.
    for (int y = 0; y < SEEY; ++y) { west.set_ter(point_sm_ms(0, y), ter_id("t_wall_wood")); }
    for (int x = 0; x < SEEX; ++x) {
        west.set_ter(point_sm_ms(x, 0), ter_id("t_wall_wood"));
        west.set_ter(point_sm_ms(x, SEEY - 1), ter_id("t_wall_wood"));
    }
    const auto reach = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(2, 1));
    CHECK(reach.at(point(0, 0)).test(idx(point_sm_ms(SEEX - 1, SEEY / 2))));

    // Walling off the missing neighbor seals the submap again.
    for (int y = 0; y < SEEY; ++y) {
        west.set_ter(point_sm_ms(SEEX - 1, y), ter_id("t_wall_wood"));
    }
    const auto sealed = submap_walkability::
        reachable_from_grid_edge(grid.lookup(), tripoint_abs_sm::zero(), point(2, 1));
    CHECK(sealed.at(point(0, 0)).none());
}
