#pragma once
#if !(defined(TILES) || defined(_WIN32))

#include "hsv_color.h"
#include "color_loader.h"

#include <optional>

namespace ncurses
{

/// The keyboard code that read_input_event put back in the ncurses queue.
auto queued_key() -> std::optional<int>;

auto color_to_RGB( const nc_color &color ) -> RGBColor;

} // namespace ncurses

#endif