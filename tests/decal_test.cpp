#include "../src/map/decal.h"
#include "../src/map/map.h"
#include "../src/map/submap.h"
#include "catch/catch.hpp"
#include "json.h"
#include "state_helpers.h"

#include <algorithm>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

namespace {

const auto decal_pos = tripoint_bub_ms{60, 60, 0};

auto tile_ids(const std::vector<decal>& found) -> std::vector<std::string> {
    auto result = std::vector<std::string>{};
    std::ranges::transform(found, std::back_inserter(result), &decal::tile_id);
    return result;
}

/// `clear_all_state` keeps map cosmetics, so a test must empty the tiles that it uses.
auto clean_map() -> map& { // *NOPAD*
    clear_all_state();
    auto& here = get_map();
    for (const auto& p : {decal_pos, decal_pos + point_rel_ms::east()}) {
        decals::remove(here, p, {});
        here.delete_graffiti(p);
    }
    return here;
}

} // namespace

/// Checks which decals a tile reports after adding some: they come back sorted by layer, oldest
/// first inside a layer, and bad or repeated input adds nothing.
TEST_CASE("decals are listed by layer and reject bad input", "[decal][map]") {
    auto& here = clean_map();

    CHECK(decals::add(here, decal_pos, {.tile_id = "top", .layer = decal_layer::above_all}));
    CHECK(decals::add(here, decal_pos, {.tile_id = "first"}));
    CHECK(decals::add(here, decal_pos, {.tile_id = "second"}));

    CHECK_FALSE(decals::add(here, decal_pos, {.tile_id = "first"}));
    CHECK_FALSE(decals::add(here, decal_pos, {.tile_id = ""}));
    CHECK_FALSE(decals::add(here, decal_pos, {.tile_id = "x", .layer = decal_layer::num_layers}));
    CHECK_FALSE(
        decals::add(here, decal_pos, {.tile_id = "x", .layer = static_cast<decal_layer>(-1)}));

    CHECK(tile_ids(decals::at(here, decal_pos))
          == std::vector<std::string>{"first", "second", "top"});
    CHECK(decals::at(here, decal_pos + point_rel_ms::east()).empty());
}

/// Checks that removal only takes what the filter selects and leaves graffiti alone, since decals
/// and graffiti share one storage list.
TEST_CASE("decals are removed by tile id and layer", "[decal][map]") {
    auto& here = clean_map();
    here.set_graffiti(decal_pos, "words");
    decals::add(here, decal_pos, {.tile_id = "a"});
    decals::add(here, decal_pos, {.tile_id = "a", .layer = decal_layer::above_all});
    decals::add(here, decal_pos, {.tile_id = "b"});

    CHECK(decals::remove(here, decal_pos, {.tile_id = "a", .layer = decal_layer::above_all}) == 1);
    CHECK(tile_ids(decals::at(here, decal_pos)) == std::vector<std::string>{"a", "b"});
    CHECK(decals::remove(here, decal_pos, {.tile_id = "missing"}) == 0);
    CHECK(decals::remove(here, decal_pos, {}) == 2);
    CHECK(decals::at(here, decal_pos).empty());
    CHECK(here.graffiti_at(decal_pos) == "words");
}

/// Overlapping decals are drawn oldest first. Erasing graffiti from the shared storage list must
/// not reorder the decals that remain.
TEST_CASE("deleting graffiti keeps the decal order", "[decal][map]") {
    auto& here = clean_map();
    here.set_graffiti(decal_pos, "words");
    decals::add(here, decal_pos, {.tile_id = "first"});
    decals::add(here, decal_pos, {.tile_id = "second"});

    here.delete_graffiti(decal_pos);

    CHECK(tile_ids(decals::at(here, decal_pos)) == std::vector<std::string>{"first", "second"});
}

/// Offset, rotation and tint are stored as text next to the tile id. Adds decals with them and
/// checks they read back unchanged, that one sprite can be placed twice, and that bad values add
/// nothing. The id with a comma checks that the saved text is split in the right places.
TEST_CASE("decals keep offset, rotation and tint", "[decal][map]") {
    auto& here = clean_map();
    const auto placed = decal{
        .tile_id = "tag,with,commas",
        .offset = point(-7, 12),
        .rotation = 315,
        .tint = RGBColor(10, 20, 30, 255),
    };

    REQUIRE(decals::add(here, decal_pos, placed));
    CHECK_FALSE(decals::add(here, decal_pos, placed));
    CHECK(decals::add(here, decal_pos, {.tile_id = "tag,with,commas"}));
    CHECK_FALSE(decals::add(here, decal_pos, {.tile_id = "x", .rotation = 30}));
    CHECK_FALSE(decals::add(here, decal_pos, {.tile_id = "x", .rotation = 360}));
    CHECK_FALSE(
        decals::add(here, decal_pos, {.tile_id = "x", .offset = point(decals::max_offset + 1, 0)}));

    const auto found = decals::at(here, decal_pos);
    REQUIRE(found.size() == 2);
    CHECK(found[0].tile_id == placed.tile_id);
    CHECK(found[0].offset == placed.offset);
    CHECK(found[0].rotation == placed.rotation);
    CHECK(found[0].tint == placed.tint);
    CHECK(found[1].offset == point());
    CHECK_FALSE(found[1].tint.has_value());
    CHECK(decals::remove(here, decal_pos, {.tile_id = "tag,with,commas"}) == 2);
}

/// Decals must survive saving. Writes a submap to JSON, loads the saved cosmetics into a new
/// submap and compares the stored entries.
TEST_CASE("decals survive submap serialization", "[decal][submap][save]") {
    auto original = submap(tripoint_abs_sm::zero(), {});
    const auto pos = point_sm_ms(5, 7);
    original.insert_cosmetic(pos, "DECAL_ABOVE_ITEMS", "1,2,90,,tag_skull");
    original.is_uniform = false;

    auto output = std::ostringstream{};
    auto writer = JsonOut(output);
    writer.start_object();
    original.store(writer);
    writer.end_object();
    auto input = std::istringstream(output.str());
    auto reader = JsonIn(input);
    const auto data = reader.get_object();
    data.allow_omitted_members();
    auto restored = submap(tripoint_abs_sm::zero(), {});
    restored.load(*data.get_raw("cosmetics"), "cosmetics", 0, tripoint_abs_ms::zero(), {});

    REQUIRE(restored.cosmetics.size() == 1);
    CHECK(restored.cosmetics.front().pos == pos);
    CHECK(restored.cosmetics.front().type == "DECAL_ABOVE_ITEMS");
    CHECK(restored.cosmetics.front().str == "1,2,90,,tag_skull");
}
