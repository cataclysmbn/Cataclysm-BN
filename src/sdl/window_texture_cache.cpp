#if defined(TILES)
#    include "sdl/window_texture_cache.h"

#    include "sdl/sdl_font.h"
#    include "sdl/sdl_utils.h"
#    include "ui/output.h"
#    include "utils/catacharset.h"

#    include <algorithm>
#    include <cstdint>
#    include <tuple>

namespace {

struct line_glyph {
    uint32_t codepoint;
    unsigned char line_id;
};

constexpr auto line_glyphs = std::array{
    line_glyph{.codepoint = LINE_XOXO_UNICODE, .line_id = LINE_XOXO_C},
    line_glyph{.codepoint = LINE_OXOX_UNICODE, .line_id = LINE_OXOX_C},
    line_glyph{.codepoint = LINE_XXOO_UNICODE, .line_id = LINE_XXOO_C},
    line_glyph{.codepoint = LINE_OXXO_UNICODE, .line_id = LINE_OXXO_C},
    line_glyph{.codepoint = LINE_OOXX_UNICODE, .line_id = LINE_OOXX_C},
    line_glyph{.codepoint = LINE_XOOX_UNICODE, .line_id = LINE_XOOX_C},
    line_glyph{.codepoint = LINE_XXXO_UNICODE, .line_id = LINE_XXXO_C},
    line_glyph{.codepoint = LINE_XXOX_UNICODE, .line_id = LINE_XXOX_C},
    line_glyph{.codepoint = LINE_XOXX_UNICODE, .line_id = LINE_XOXX_C},
    line_glyph{.codepoint = LINE_OXXX_UNICODE, .line_id = LINE_OXXX_C},
    line_glyph{.codepoint = LINE_XXXX_UNICODE, .line_id = LINE_XXXX_C},
    line_glyph{.codepoint = LINE_XDXO_UNICODE, .line_id = LINE_XDXO_C},
    line_glyph{.codepoint = LINE_DXOX_UNICODE, .line_id = LINE_DXOX_C},
    line_glyph{.codepoint = LINE_XOXD_UNICODE, .line_id = LINE_XOXD_C},
    line_glyph{.codepoint = LINE_OXDX_UNICODE, .line_id = LINE_OXDX_C},
};

template <typename F> auto for_each_cell(const cata_cursesport::WINDOW& win, F&& f) -> void {
    for (int y = 0; y < win.height; ++y) {
        for (int x = 0; x < win.width; ++x) { f(point(x, y), win.line[y].chars[x]); }
    }
}

} // namespace

auto draw_curses_cell(
    const curses_paint& paint, const cata_cursesport::cursecell& cell, const point p) -> void {
    const auto& [renderer, geometry, font, ascii_lines] = paint;
    if (cell.ch.empty()) {
        return; // second cell of a multi-cell character
    }
    // Spaces are used a lot, so this does help noticeably
    if (cell.ch == " ") {
        geometry->rect(renderer, p, font.width, font.height, font.palette[cell.BG]);
        return;
    }
    const auto codepoint = UTF8_getch(cell.ch);
    const auto cw = codepoint == UNKNOWN_UNICODE ? 1 : utf8_width(cell.ch);
    if (cw < 1) {
        // utf8_width() may return a negative width
        return;
    }
    const auto line = std::ranges::find(line_glyphs, codepoint, &line_glyph::codepoint);
    const auto is_line = line != line_glyphs.end();
    const auto use_lines = codepoint == UNKNOWN_UNICODE || (ascii_lines && is_line);
    geometry->rect(renderer, p, font.width * cw, font.height, font.palette[cell.BG]);
    if (use_lines) {
        const auto uc = is_line ? line->line_id : static_cast<unsigned char>(cell.ch[0]);
        font.draw_ascii_lines(renderer, geometry, uc, p, cell.FG);
    } else {
        font.OutputChar(renderer, geometry, cell.ch, p, cell.FG);
    }
}

auto window_texture_cache::draw(
    const curses_paint& paint, const cata_cursesport::WINDOW& win, const point dest) -> void {
    const auto& renderer = paint.renderer;
    const auto& font = paint.font;
    const auto cell_at = [&](const point p) { return point(p.x * font.width, p.y * font.height); };
    const auto size = cell_at(point(win.width, win.height));
    if (size.x <= 0 || size.y <= 0) { return; }

    const auto key = std::array{win.pos.x, win.pos.y, win.width, win.height};
    auto& e = entries[key];
    const auto style = std::tuple{&font, point(font.width, font.height), paint.ascii_lines};
    const auto fresh = !e.texture || e.style != style;
    if (fresh) {
        e.texture.reset(SDL_CreateTexture(
            renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, size.x, size.y));
        if (!e.texture) {
            entries.erase(key);
            for_each_cell(win, [&](const point p, const auto& cell) {
                draw_curses_cell(paint, cell, dest + cell_at(p));
            });
            return;
        }
        SDL_SetTextureBlendMode(e.texture.get(), SDL_BLENDMODE_NONE);
        e.style = style;
    }

    const auto same_cells =
        !fresh
        && std::ranges::equal(win.line, e.lines, {}, &cata_cursesport::curseline::chars,
                              &cata_cursesport::curseline::chars);
    // switching the render target flushes queued draws, so skip it when no cell changed
    if (!same_cells) {
        const auto state = sdl_save_render_state<sdl_render_state_flags::render_target>(
            renderer.get());
        SDL_SetRenderTarget(renderer.get(), e.texture.get());
        if (fresh) {
            SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
            SDL_RenderClear(renderer.get());
        }
        for_each_cell(win, [&](const point p, const auto& cell) {
            if (fresh || cell != e.lines[p.y].chars[p.x]) {
                draw_curses_cell(paint, cell, cell_at(p));
            }
        });
        sdl_restore_render_state(renderer.get(), state);
        e.lines = win.line;
    }

    const auto dst = SDL_FRect{
        .x = static_cast<float>(dest.x),
        .y = static_cast<float>(dest.y),
        .w = static_cast<float>(size.x),
        .h = static_cast<float>(size.y)};
    SDL_RenderTexture(renderer.get(), e.texture.get(), nullptr, &dst);
}

auto window_texture_cache::clear() -> void { entries.clear(); }

#endif // TILES
