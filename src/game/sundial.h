#pragma once

#include "calendar.h"
#include "color.h"

#include <string>

class Character;

namespace sundial {

enum class time_of_day { night, twilight, day };

/// Everything `render` needs to draw the sky bar. Light is expressed as sight range in cells.
struct sky_state {
    int width = 0;
    /// False when the sky cannot be seen or the viewer cannot see at all.
    bool visible = true;
    /// Azimuth of the sun in degrees; 180 is the center of the bar and the moon is opposite.
    float sun_azimuth_deg = 180.0f;
    /// The sun is drawn by day and as a red mark at twilight; the moon is drawn unless it is day.
    time_of_day time = time_of_day::day;
    moon_phase phase = MOON_NEW;
    /// Sight range in full daylight, which the bar's width is scaled to.
    int range_day = 1;
    /// Sight range provided by the natural light, and by it without the weather's dimming.
    int range = 0;
    int range_ideal = 0;
    /// Glyph drawn at the sun's position by day.
    std::string sun_glyph = "*";
    /// Glyph and color drawn over the sky that the weather obscures.
    std::string weather_glyph = " ";
    nc_color weather_color = c_white;
};

/// Fake azimuth of the sun in degrees that only depends on the time of day: 0 at midnight, which
/// is the left of the bar, 180 at noon, the center, and approaching 360 just before the next
/// midnight.
auto sun_azimuth(const time_point& when) -> float;

/// Draws the sky as a colorized bar. The sky lit by the main light source is highlighted in
/// proportion to how far the viewer can see; the sun with a highlight and the moon, the main light
/// at night, with a yellow background. The lit sky that the weather hides is drawn with the weather
/// glyph.
auto render(const sky_state& state) -> std::string;

/// Draws the sky as `viewer` sees it, from the current time, weather and map light. `width` is the
/// width of the whole bar including the brackets.
auto text(const Character& viewer, int width) -> std::string;

} // namespace sundial
