#pragma once

#if defined(TILES)

#    include "point.h"
#    include "sdl_geometry.h"

#    include <memory>

class Font;

/// The terminal that curses windows draw on, as catacurses::init_interface() sets it up.
struct sdl_terminal {
    std::unique_ptr<Font> font;
    GeometryRenderer_Ptr geometry;
    /// Cell size in pixels, kept in fontwidth and fontheight.
    point cell_size;
    /// Terminal size in cells.
    point size;
    /// Window size in pixels. Uncached windows skip cells outside it.
    point window_size;
    /// true when the next window draw first clears the display buffer.
    bool clear_display_buffer = false;
};

/// Installs @p terminal and returns the terminal that it replaces.
/// Tests call it because they have no game window. Uncached windows also need a tile context,
/// e.g. from tile_context_fixture. Call it again with the result to restore
/// the old terminal. Each call also clears the screen framebuffers and the window textures.
/// Example: swap_sdl_terminal({.font = f, .geometry = g, .cell_size = point(4, 6),
/// .size = point(4, 3), .window_size = point(16, 18)}) makes windows draw with the 4x6 font f
/// on a 4x3 terminal and returns the game terminal, which has no font in tests.
auto swap_sdl_terminal(sdl_terminal terminal) -> sdl_terminal;

#endif // TILES
