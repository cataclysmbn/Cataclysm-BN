#if defined(TILES) && defined(DYNAMIC_ATLAS)

#    include "cata_tiles.h"
#    include "catch/catch.hpp"
#    include "dynamic_atlas.h"
#    include "sdl_wrappers.h"
#    include "sdltiles.h"
#    include "tile_helpers.h"

#    include <SDL3/SDL.h>
#    include <algorithm>
#    include <cstdint>
#    include <cstring>
#    include <ranges>
#    include <set>

namespace {

/// Number of distinct RGBA values in the CPU copy of the sheet region that holds @p tex.
auto distinct_colors(dynamic_atlas& atlas, const texture& tex) -> size_t {
    const auto [found, sheet, rect] = atlas.readback_find(tex);
    REQUIRE(found);
    const auto rgba = to_rgba(sheet);
    const auto* const pixels = static_cast<const std::uint8_t*>(rgba->pixels);
    auto colors = std::set<std::uint32_t>{};
    std::ranges::for_each(std::views::iota(rect.y, rect.y + rect.h), [&](const int y) {
        std::ranges::for_each(std::views::iota(rect.x, rect.x + rect.w), [&](const int x) {
            auto value = std::uint32_t{};
            std::memcpy(&value, pixels + y * rgba->pitch + x * 4, sizeof(value));
            colors.insert(value);
        });
    });
    return colors.size();
}

} // namespace

/// Checks the CPU copy of the tile atlas that tinted sprites are built from.
/// Builds the "unknown" tile sprite at 0.37 brightness, which adds an atlas sheet. The dimmed
/// sprite has as many distinct colors as the source sprite. A sprite built from a missed lookup is
/// one flat magenta color. Every atlas sheet holds the same pixels on the CPU as on the GPU.
TEST_CASE("tinted_sprite_build_keeps_atlas_cpu_copy_equal_to_gpu", "[tiles]") {
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    if (!fixture.valid()) {
        WARN("skipped: this environment cannot set up a headless tile context");
        return;
    }
    const auto& ts = *tilecontext->current_tileset();
    auto& atlas = *ts.texture_atlas();

    const auto* const unknown = ts.find_tile_type("unknown");
    REQUIRE(unknown != nullptr);
    const auto* const sprites = unknown->sprite.fg.pick(0);
    REQUIRE((sprites != nullptr && !sprites->empty()));
    const auto build = [&](const float brightness) {
        auto tint = tint_config{};
        tint.brightness = brightness;
        const auto built =
            ts.get_or_default(sprites->front(), TILESET_NO_MASK, tileset_fx_type::none, tint);
        REQUIRE(built.tex != nullptr);
        return built.tex;
    };
    const auto* const source = build(1.0f);
    const auto sheets_before = std::ranges::distance(atlas);

    const auto* const dim = build(0.37f);
    REQUIRE(std::ranges::distance(atlas) > sheets_before);

    REQUIRE(distinct_colors(atlas, *source) > 1);
    CHECK(distinct_colors(atlas, *dim) == distinct_colors(atlas, *source));
    std::ranges::for_each(atlas, [](const dynamic_atlas::sprite_sheet& sheet) {
        REQUIRE(sheet.surface != nullptr);
        const auto cpu = to_rgba(sheet.surface.get());
        CHECK(same_pixels(
            cpu.get(), texture_pixels(get_sdl_renderer().get(), sheet.texture.get()).get()));
    });
}

#endif // TILES && DYNAMIC_ATLAS
