#if defined(TILES)

#    include "catch/catch.hpp"
#    include "platform/cursesdef.h"
#    include "platform/cursesport.h"
#    include "sdl/sdl_font.h"
#    include "sdl/sdl_geometry.h"
#    include "sdl/sdl_wrappers.h"
#    include "sdl/window_texture_cache.h"
#    include "tile_helpers.h"

#    include <SDL3/SDL.h>
#    include <memory>
#    include <string>

namespace {

/// Paints each glyph as a block colored by its character and counts the glyphs it paints.
class block_font: public Font {
public:
    explicit block_font(const palette_array& palette): Font(4, 6, palette) {}
    auto isGlyphProvided(const std::string& /*ch*/) const -> bool override { return true; }
    // Font declares this signature
    void OutputChar(
        const SDL_Renderer_Ptr& renderer, const GeometryRenderer_Ptr& /*geometry*/,
        const std::string& ch, const point p, const unsigned char color,
        const float /*opacity*/) override {
        ++glyphs;
        const auto shade = static_cast<Uint8>(ch.front() * 2);
        SDL_SetRenderDrawColor(renderer.get(), shade, static_cast<Uint8>(color * 16), 255, 255);
        const auto rect = SDL_FRect{
            .x = static_cast<float>(p.x + 1), .y = static_cast<float>(p.y + 1), .w = 2, .h = 4};
        SDL_RenderFillRect(renderer.get(), &rect);
    }
    int glyphs = 0;
};

auto make_palette() -> palette_array {
    auto palette = palette_array{};
    for (auto i = 0; i < static_cast<int>(palette.size()); ++i) {
        palette[i] = SDL_Color{.r = static_cast<Uint8>(i * 12), .g = 40, .b = 90, .a = 255};
    }
    return palette;
}

} // namespace

/// Checks that a cached window repaints only changed cells and still matches a direct draw.
/// Draws a 4x3 window of letters at (4, 6) through the cache, changes one letter and its color,
/// and draws it again. The second draw paints one glyph, and a third draw with no change paints
/// none. The screen then holds the same pixels as a direct draw of every cell. After clear(),
/// the next draw paints all 12 glyphs. A draw with ASCII line drawing switched on paints all 12
/// glyphs again, since it can change how box drawing characters look.
TEST_CASE("window_texture_cache_repaints_only_changed_cells", "[tiles]") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) {
        WARN("skipped: SDL video is not initialized");
        return;
    }
    const auto window = SDL_Window_Ptr(
        SDL_CreateWindow("window_texture_cache_test", 64, 64, SDL_WINDOW_HIDDEN));
    REQUIRE(window);
    const auto renderer = SDL_Renderer_Ptr(SDL_CreateRenderer(window.get(), "software"));
    REQUIRE(renderer);
    const auto geometry = GeometryRenderer_Ptr(std::make_unique<DefaultGeometryRenderer>());
    const auto palette = make_palette();
    auto font = block_font(palette);

    const auto make_screen = [&] {
        auto screen = SDL_Texture_Ptr(SDL_CreateTexture(
            renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 32, 32));
        SDL_SetRenderTarget(renderer.get(), screen.get());
        SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
        SDL_RenderClear(renderer.get());
        return screen;
    };
    const auto w = catacurses::newwin(3, 4, point(1, 1));
    auto& win = *w.get<cata_cursesport::WINDOW>();
    mvwprintw(w, point(0, 0), "abcd");
    mvwprintw(w, point(0, 1), "efgh");
    mvwprintw(w, point(0, 2), "ijkl");
    const auto dest = point(4, 6);

    const auto paint = curses_paint{.renderer = renderer, .geometry = geometry, .font = font};
    const auto cached_screen = make_screen();
    auto cache = window_texture_cache();
    const auto glyphs_drawn = [&](const curses_paint& p) {
        font.glyphs = 0;
        cache.draw(p, win, dest);
        return font.glyphs;
    };
    CHECK(glyphs_drawn(paint) == 12);

    win.line[1].chars[2].ch = "x";
    win.line[1].chars[2].FG = catacurses::cyan;
    win.line[1].chars[2].BG = catacurses::red;
    CHECK(glyphs_drawn(paint) == 1);
    CHECK(glyphs_drawn(paint) == 0);
    const auto cached = texture_pixels(renderer.get(), cached_screen.get());

    const auto direct_screen = make_screen();
    for (int y = 0; y < win.height; ++y) {
        for (int x = 0; x < win.width; ++x) {
            draw_curses_cell(
                paint, win.line[y].chars[x], dest + point(x * font.width, y * font.height));
        }
    }
    CHECK(same_pixels(cached.get(), texture_pixels(renderer.get(), direct_screen.get()).get()));

    cache.clear();
    CHECK(glyphs_drawn(paint) == 12);

    auto line_paint = paint;
    line_paint.ascii_lines = true;
    CHECK(glyphs_drawn(line_paint) == 12);
}

#endif // TILES
