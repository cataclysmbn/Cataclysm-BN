#if defined(TILES)

#    include "sdl/temperature_heatmap.h"

#    include <algorithm>
#    include <cmath>

auto temperature_heatmap_color(const units::temperature temp) -> SDL_Color {
    const auto heat =
        std::clamp((units::to_millidegree_celsius(temp) / 1000.0 + 10.0) / 50.0, 0.0, 1.0);
    const auto shade = [](const double x) { return static_cast<Uint8>(std::lround(255.0 * x)); };
    return heat < 0.5
             ? SDL_Color{.r = shade(heat * 2), .g = shade(heat * 2), .b = 255, .a = 255}
             : SDL_Color{.r = 255, .g = shade((1 - heat) * 2), .b = shade((1 - heat) * 2), .a = 255};
}

#endif
