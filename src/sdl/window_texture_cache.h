#pragma once

#if defined(TILES)

#    include "math/point.h"
#    include "platform/cursesport.h"
#    include "sdl/sdl_geometry.h"
#    include "sdl/sdl_wrappers.h"

#    include <array>
#    include <map>
#    include <tuple>
#    include <vector>

class Font;

/// Where and with what curses cells are painted.
struct curses_paint {
    const SDL_Renderer_Ptr& renderer;
    const GeometryRenderer_Ptr& geometry;
    Font& font;
    /// Draw box drawing characters with the font's line routine.
    bool ascii_lines = false;
};

/// Draws one curses cell at pixel @p p: the background, then the glyph.
auto draw_curses_cell(const curses_paint& paint, const cata_cursesport::cursecell& cell, point p)
    -> void;

/// Keeps the pixels of windows in one texture per window rectangle.
/// A draw paints only the cells that differ from the last draw at the same rectangle,
/// then copies the texture to the current render target at @p dest.
class window_texture_cache {
public:
    auto draw(const curses_paint& paint, const cata_cursesport::WINDOW& win, point dest) -> void;
    /// Drops all textures; call when render target contents are lost or the renderer goes away.
    auto clear() -> void;

private:
    struct entry {
        SDL_Texture_Ptr texture;
        std::vector<cata_cursesport::curseline> lines;
        /// Font, font size and ascii_lines of the last draw.
        std::tuple<const Font*, point, bool> style;
    };
    std::map<std::array<int, 4>, entry> entries;
};

#endif // TILES
