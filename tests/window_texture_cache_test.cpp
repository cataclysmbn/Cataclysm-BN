#if defined(TILES)

#    include "cata_utility.h"
#    include "catch/catch.hpp"
#    include "cursesdef.h"
#    include "cursesport.h"
#    include "game_ui.h"
#    include "options.h"
#    include "options_helpers.h"
#    include "sdl/sdltiles_test_seams.h"
#    include "sdl/window_texture_cache.h"
#    include "sdl_font.h"
#    include "sdl_geometry.h"
#    include "sdl_wrappers.h"
#    include "sdltiles.h"
#    include "tile_helpers.h"

#    include <SDL3/SDL.h>
#    include <algorithm>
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

/// A black 32x32 render target, set as the current target of @p renderer.
auto make_screen(const SDL_Renderer_Ptr& renderer) -> SDL_Texture_Ptr {
    auto screen = SDL_Texture_Ptr(SDL_CreateTexture(
        renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 32, 32));
    SDL_SetRenderTarget(renderer.get(), screen.get());
    SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
    SDL_RenderClear(renderer.get());
    return screen;
}

/// Paints every cell of @p w at its terminal position with draw_curses_cell().
auto paint_cells(const curses_paint& paint, const catacurses::window& w) -> void {
    const auto& win = *w.get<cata_cursesport::WINDOW>();
    const auto& font = paint.font;
    for (auto y = 0; y < win.height; ++y) {
        for (auto x = 0; x < win.width; ++x) {
            draw_curses_cell(paint, win.line[y].chars[x],
                             point((win.pos.x + x) * font.width, (win.pos.y + y) * font.height));
        }
    }
}

} // namespace

/// Checks that wnoutrefresh() shows a sidebar panel marked with cache_window_pixels() and a
/// popup without the cache the same way as painting every cell directly.
/// The panel is 4x3 cells at (1, 0), so a draw at the wrong place fails the pixel check. The test
/// makes it again for each frame, as game::draw_panels() does. The popup is 2x2 cells at (2, 1),
/// over the middle of the panel,
/// and stays open. The test draws 6 frames:
/// 1. Panel, then popup. The panel paints 12 glyphs.
/// 2. The same again. The panel copies its old pixels over the popup and paints 0 glyphs,
///    so the popup must paint its 4 glyphs again.
/// 3. Panel with "f" at (1, 1) changed to "x", then popup. The panel paints 1 glyph.
/// 4. Popup, then panel. The panel covers the popup.
/// 5. The same after reinitialize_framebuffer(true), which a window resize calls. The panel
///    paints 12 glyphs, because the call drops the window textures.
/// 6. The same with the USE_DRAW_ASCII_LINES_ROUTINE option switched. The panel paints
///    12 glyphs, because the option changes how box drawing characters look.
/// After each frame, the screen must match a screen painted cell by cell with draw_curses_cell()
/// in the same order, and no panel line may stay marked as touched.
TEST_CASE("draws_cached_panel_and_uncached_popup_in_order", "[tiles]") {
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    if (!fixture.valid()) {
        WARN("skipped: this environment cannot set up a headless tile context");
        return;
    }
    const auto& renderer = get_sdl_renderer();
    const auto geometry = GeometryRenderer_Ptr(std::make_unique<DefaultGeometryRenderer>());
    const auto palette = make_palette();
    auto owned_font = std::make_unique<block_font>(palette);
    auto& font = *owned_font;
    // keep clear_display_buffer off: the loading screen sets it, and with it on the game
    // draws the next window to the display buffer, which tests do not have
    auto game_terminal = swap_sdl_terminal({
        .font = std::move(owned_font),
        .geometry = std::make_unique<DefaultGeometryRenderer>(),
        .cell_size = point(4, 6),
        .size = point(5, 3),
        .window_size = point(20, 18),
    });
    const auto restore = on_out_of_scope([&] { swap_sdl_terminal(std::move(game_terminal)); });
    const auto paint = curses_paint{.renderer = renderer, .geometry = geometry, .font = font};

    const auto popup = catacurses::newwin(2, 2, point(2, 1));
    const auto screen = make_screen(renderer);
    // returns the glyphs the panel painted
    const auto draw_frame = [&](const std::string& middle, const bool popup_on_top) {
        const auto panel = catacurses::newwin(3, 4, point(1, 0));
        cache_window_pixels(panel);
        mvwprintw(panel, point(0, 0), "abcd");
        mvwprintw(panel, point(0, 1), middle);
        mvwprintw(panel, point(0, 2), "ijkl");
        mvwprintw(popup, point(0, 0), "PQ");
        mvwprintw(popup, point(0, 1), "RS");
        const auto order = popup_on_top ? std::array{panel, popup} : std::array{popup, panel};

        SDL_SetRenderTarget(renderer.get(), screen.get());
        auto panel_glyphs = 0;
        for (const auto& w : order) {
            font.glyphs = 0;
            catacurses::wnoutrefresh(w);
            if (w == panel) { panel_glyphs = font.glyphs; }
        }
        const auto& lines = panel.get<cata_cursesport::WINDOW>()->line;
        CHECK(std::ranges::none_of(lines, &cata_cursesport::curseline::touched));
        const auto drawn = texture_pixels(renderer.get(), screen.get());

        const auto expected = make_screen(renderer);
        for (const auto& w : order) { paint_cells(paint, w); }
        CHECK(same_pixels(drawn.get(), texture_pixels(renderer.get(), expected.get()).get()));
        return panel_glyphs;
    };
    CHECK(draw_frame("efgh", true) == 12);
    CHECK(draw_frame("efgh", true) == 0);
    CHECK(draw_frame("exgh", true) == 1);
    CHECK(draw_frame("exgh", false) == 0);
    reinitialize_framebuffer(true);
    CHECK(draw_frame("exgh", false) == 12);
    const auto lines_option = "USE_DRAW_ASCII_LINES_ROUTINE";
    const auto switched =
        override_option(lines_option, get_option<bool>(lines_option) ? "false" : "true");
    CHECK(draw_frame("exgh", false) == 12);
}

#endif // TILES
