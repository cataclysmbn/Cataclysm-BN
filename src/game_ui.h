#pragma once

namespace catacurses
{
class window;
} // namespace catacurses

namespace game_ui
{
void init_ui();
} // namespace game_ui

// defined in sdltiles.cpp
void to_map_font_dim_width( int &w );
void to_map_font_dim_height( int &h );
void to_map_font_dimension( int &w, int &h );
void from_map_font_dimension( int &w, int &h );
void to_overmap_font_dimension( int &w, int &h );
void reinitialize_framebuffer( bool force_invalidate = false );


/// Keeps the pixels of @p w between draws, so a redraw paints only the cells that changed.
/// Use it for windows that are created again at the same place on every draw.
auto cache_window_pixels( const catacurses::window &w ) -> void;
