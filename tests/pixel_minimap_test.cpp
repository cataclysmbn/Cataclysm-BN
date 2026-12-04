#include "catch/catch.hpp"
#include "character/avatar.h"
#include "state_helpers.h"

#if defined(TILES)

#    include "sdl/pixel_minimap.h"
#    include "sdl/sdl_geometry.h"
#    include "sdl/sdl_wrappers.h"
#    include "sdl/sdltiles.h"
#    include "tile_helpers.h"

#    include <SDL3/SDL.h>

/// Check the auto-travel route (Character::omt_path) on the pixel minimap.
/// Set a route from the player's overmap tile to 2 tiles east, draw a 240x240 minimap on a
/// headless renderer, and count the pixels in pixel_minimap::route_color.
/// Expect some pixels with the route, and none after you clear the route.
TEST_CASE("draws auto-travel route on pixel minimap", "[minimap][tiles]") {
    clear_all_state();
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    if (!fixture.valid()) {
        WARN("skipped: this environment cannot set up a headless tile context");
        return;
    }
    auto& you = get_avatar();
    const auto geometry = GeometryRenderer_Ptr(std::make_unique<DefaultGeometryRenderer>());
    auto minimap = pixel_minimap(get_sdl_renderer(), geometry);
    const auto rect = SDL_Rect{.x = 0, .y = 0, .w = 240, .h = 240};
    const auto route_pixels = [&] {
        // clear the last frame, which shows through transparent parts of the minimap
        SDL_SetRenderDrawColor(get_sdl_renderer().get(), 0, 0, 0, 0xFF);
        SDL_RenderClear(get_sdl_renderer().get());
        minimap.draw(rect, you.bub_pos());
        const auto surface = SDL_Surface_Ptr(SDL_RenderReadPixels(get_sdl_renderer().get(), &rect));
        REQUIRE(surface);
        auto count = 0;
        for (int y = 0; y < surface->h; y++) {
            for (int x = 0; x < surface->w; x++) {
                auto c = SDL_Color{};
                SDL_ReadSurfacePixel(surface.get(), x, y, &c.r, &c.g, &c.b, &c.a);
                const auto& r = pixel_minimap::route_color;
                count += c.r == r.r && c.g == r.g && c.b == r.b;
            }
        }
        return count;
    };

    const auto here = you.abs_omt_pos();
    you.omt_path = {here + point(2, 0), here + point(1, 0), here};
    const auto with_route = route_pixels();
    you.omt_path.clear();
    CHECK(with_route > 0);
    CHECK(route_pixels() == 0);
}

#endif
