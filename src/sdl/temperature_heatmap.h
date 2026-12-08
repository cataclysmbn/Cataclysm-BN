#pragma once

#if defined(TILES)

#    include "units_temperature.h"

#    include <SDL3/SDL.h>

/// Tile color of the debug temperature overlay: blue at -10 °C and below, white at 15 °C, red at
/// 40 °C and above.
auto temperature_heatmap_color(units::temperature temp) -> SDL_Color;

#endif
