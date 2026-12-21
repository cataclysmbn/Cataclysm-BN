#include "game/sundial.h"

#include "calendar.h"
#include "character.h"
#include "color.h"
#include "game.h"
#include "game_constants.h"
#include "map/lightmap.h"
#include "map/map.h"
#include "weather/weather.h"
#include "weather/weather_type.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

/// Cells to color, inclusive. `left` is -1 when no cell is covered.
struct cell_span {
    int left = -1;
    int right = -1;

    auto contains(int i) const -> bool { return i >= left && i <= right; }
};

/// `covers` cells centered on `center`, slid so that they stay within `width` cells.
auto span_around(int center, int covers, int width) -> cell_span {
    const auto max_index = width - 1;
    if (covers <= 0) { return {}; }
    if (covers >= width) { return {.left = 0, .right = max_index}; }
    auto left = center - covers / 2;
    auto right = left + covers - 1;
    if (left < 0) {
        right -= left;
        left = 0;
    }
    if (right > max_index) {
        left -= right - max_index;
        right = max_index;
    }
    return {.left = left, .right = right};
}

auto wrap_degrees(float degrees) -> float { return degrees >= 360.0f ? degrees - 360.0f : degrees; }

} // namespace

namespace sundial {

auto sun_azimuth(const time_point& when) -> float {
    return 360.0f * static_cast<float>(time_past_midnight(when) / 1_days);
}

auto render(const sky_state& state) -> std::string {
    // Not using the "correct" symbols, 🌖 and so forth, because they are not in unifont.
    static const std::vector<std::string> moon_phases{"○", "☽", "◑", "◕", "●", "◕", "◐", "☾"};

    const auto width = state.width - 2;
    if (!state.visible || state.range_day <= 0) {
        return "[" + (width > 0 ? std::string(width, '?') : "") + "]";
    }

    const auto scale = 360.0f / static_cast<float>(std::max(width - 1, 1));
    const auto sun_idx = static_cast<int>(std::round(wrap_degrees(state.sun_azimuth_deg) / scale));
    const auto moon_idx = static_cast<int>(
        std::round(wrap_degrees(state.sun_azimuth_deg + 180.0f) / scale));

    const auto lit_by_moon = state.time == time_of_day::night;
    const auto light_idx = lit_by_moon ? moon_idx : sun_idx;
    const auto span_for = [&](int range) {
        return span_around(light_idx, range * width / state.range_day, width);
    };
    const auto lit = span_for(state.range);
    const auto hidden = span_for(state.range_ideal);

    auto ret = std::string("[");
    auto current_color = c_white;
    auto chars = std::string();
    for (auto i = 0; i < width; i++) {
        auto ch = std::string(" ");
        auto color = nc_color(c_white);

        if (i == sun_idx) {
            if (state.time == time_of_day::twilight) {
                ch = "_";
                color = c_red;
            } else if (state.time == time_of_day::day) {
                ch = state.sun_glyph;
                color = c_yellow;
            }
        } else if (i == moon_idx && state.time != time_of_day::day) {
            ch = moon_phases[state.phase];
        }

        if (lit.contains(i)) {
            color = lit_by_moon ? yellow_background(color) : hilite(color);
        } else if (hidden.contains(i)) {
            ch = state.weather_glyph;
            color = state.weather_color;
        }

        if (color != current_color) {
            if (!chars.empty()) { ret += colorize(chars, current_color); }
            current_color = color;
            chars.clear();
        }
        chars += ch;
    }
    if (!chars.empty()) { ret += colorize(chars, current_color); }
    return ret + "]";
}

auto text(const Character& viewer, int width) -> std::string {
    const auto& wtype = *get_weather().weather_id;
    const auto range_day = std::min(
        viewer.sight_range(static_cast<int>(default_daylight_level())), viewer.unimpaired_range());
    const auto range_for = [&viewer, range_day](float light) {
        return light > 0.0f ? std::min(viewer.sight_range(static_cast<int>(light)), range_day) : 0;
    };
    // How far the viewer can see, the way the game's own line of sight check works it out:
    // from the light on the viewer's tile, capped by the range in full daylight.
    const auto range = range_for(get_map().ambient_light_at(viewer.bub_pos()));
    // How far they could see if the weather did not dim the natural light. This is the natural
    // light before the weather is applied, never less than what they actually see.
    const auto range_ideal =
        std::max(range, range_for(std::max(sunlight(calendar::turn), LIGHT_AMBIENT_MINIMAL)));
    const auto time =
        is_day(calendar::turn) ? time_of_day::day
        : is_dawn(calendar::turn) || is_dusk(calendar::turn)
            ? time_of_day::twilight
            : time_of_day::night;
    return render({
        .width = width,
        .visible = weather::can_see_sky(get_map(), viewer.bub_pos()),
        .sun_azimuth_deg = sun_azimuth(calendar::turn),
        .time = time,
        .phase = get_moon_phase(calendar::turn),
        .range_day = range_day,
        .range = range,
        .range_ideal = range_ideal,
        .sun_glyph = wtype.get_sun_symbol(),
        .weather_glyph = wtype.get_symbol(),
        .weather_color = wtype.color,
    });
}

} // namespace sundial
