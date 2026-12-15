#include "game_ui.h"

#if !defined(TILES)

void reinitialize_framebuffer( const bool /*force_invalidate*/ )
{
    return;
}

auto cache_window_pixels( const catacurses::window & ) -> void
{
}

void to_map_font_dim_width( int & )
{
    return;
}

void to_map_font_dim_height( int & )
{
    return;
}

void to_map_font_dimension( int &, int & )
{
    return;
}
void from_map_font_dimension( int &, int & )
{
    return;
}
void to_overmap_font_dimension( int &, int & )
{
    return;
}

#endif
