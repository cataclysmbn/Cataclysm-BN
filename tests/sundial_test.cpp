#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "character.h"
#include "color.h"
#include "creature.h"
#include "game.h"
#include "game/sundial.h"
#include "map/lightmap.h"
#include "map_helpers.h"
#include "output.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "weather/weather.h"

#include <algorithm>
#include <string>

static const efftype_id effect_blind("blind");
static const efftype_id effect_sleep("sleep");

namespace {

/// A bar 11 cells wide with room for 9 cells of sky, seen on a clear day.
auto make_sky() -> sundial::sky_state {
    return {
        .width = 11,
        .sun_azimuth_deg = 180.0f,
        .range_day = 60,
        .range = 60,
        .range_ideal = 60,
    };
}

/// The characters of the bar without color tags, one string per cell for ASCII and multi-byte
/// alike.
auto plain(const std::string& bar) -> std::string { return remove_color_tags(bar); }

} // namespace

/// Checks that a bar that cannot show the sky is filled with question marks.
/// The sky is hidden when `visible` is false and when the viewer has no sight range at all.
/// The second case divides by the daylight range, so a zero range must be handled before that.
TEST_CASE("sundial_shows_question_marks_without_sky_or_sight", "[sundial]") {
    auto sky = make_sky();
    sky.visible = false;
    CHECK(sundial::render(sky) == "[?????????]");

    sky = make_sky();
    sky.range_day = 0;
    CHECK(sundial::render(sky) == "[?????????]");

    sky = make_sky();
    sky.width = 2;
    CHECK(sundial::render(sky) == "[]");
}

/// Checks the sun is drawn in the center at midday and a quarter along at sunrise, with the moon
/// opposite it. Twilight is the only time both are drawn, with the sun as `_`. The sky is left
/// unlit so only the glyphs are in the bar.
TEST_CASE("sundial_places_sun_and_moon_opposite_each_other", "[sundial]") {
    auto sky = make_sky();
    sky.range = 0;
    sky.range_ideal = 0;
    sky.phase = MOON_FULL;
    sky.time = sundial::time_of_day::twilight;

    // 9 cells of sky, 45 degrees each: the moon is at azimuth 0, the first cell.
    CHECK(sundial::render(sky)
          == "[<color_c_white>●   </color><color_c_red>_</color><color_c_white>    </color>]");

    // Sunrise is azimuth 90, cell 2, so the moon is at azimuth 270, cell 6.
    sky.sun_azimuth_deg = 90.0f;
    CHECK(sundial::render(sky)
          == "[<color_c_white>  </color><color_c_red>_</color><color_c_white>   ●  </color>]");
}

/// Checks the moon is left out of the bar by day, and the sun is left out at night.
TEST_CASE("sundial_omits_moon_by_day_and_sun_by_night", "[sundial]") {
    auto sky = make_sky();
    sky.range = 0;
    sky.range_ideal = 0;
    sky.phase = MOON_FULL;
    sky.time = sundial::time_of_day::day;
    CHECK(sundial::render(sky)
          == "[<color_c_white>    </color><color_c_yellow>*</color><color_c_white>    </color>]");

    sky.time = sundial::time_of_day::night;
    CHECK(sundial::render(sky) == "[<color_c_white>●        </color>]");
}

/// Checks sky the main light source lights is highlighted in proportion to what the viewer can see,
/// and the part the weather hides is drawn with the weather glyph instead.
TEST_CASE("sundial_marks_sky_hidden_by_weather", "[sundial]") {
    auto sky = make_sky();
    sky.time = sundial::time_of_day::twilight;
    sky.weather_glyph = "~";
    // The viewer sees as far as possible, so all of the sky is highlighted.
    CHECK(sundial::render(sky)
          == "[<color_h_white>○   </color><color_h_red>_</color><color_h_white>    </color>]");

    // Rain halves what the viewer can see, so the weather glyphs cover the rest of the sky.
    sky.range = 30;
    CHECK(
        sundial::render(sky)
        == "[<color_c_white>~~</color><color_h_white>  </color><color_h_red>_</color><color_h_white> </color><color_c_white>~~~</color>]");

    // At night the moon lights the sky and is highlighted with a yellow background instead.
    sky.range = 60;
    sky.time = sundial::time_of_day::night;
    CHECK(sundial::render(sky) == "[<color_c_white_yellow>○        </color>]");
}

/// Checks the sun is drawn with the glyph of the weather, apart from the weather glyph that marks
/// the sky the weather blocks.
TEST_CASE("sundial_draws_sun_with_weather_sun_glyph", "[sundial]") {
    auto sky = make_sky();
    sky.range = 30;
    sky.sun_glyph = "S";
    sky.weather_glyph = "~";
    CHECK(
        sundial::render(sky)
        == "[<color_c_white>~~</color><color_h_white>  </color><color_h_yellow>S</color><color_h_white> </color><color_c_white>~~~</color>]");
}

/// Checks the fake azimuth only depends on the time of day: left at midnight, center at noon and
/// right just before the next midnight, whatever the sunrise and sunset are.
TEST_CASE("sun_azimuth_follows_time_of_day", "[sundial]") {
    const time_point midnight = calendar::turn_zero + 1_days;
    CHECK(sundial::sun_azimuth(midnight) == Approx(0.0f));
    CHECK(sundial::sun_azimuth(midnight + 6_hours) == Approx(90.0f));
    CHECK(sundial::sun_azimuth(midnight + 12_hours) == Approx(180.0f));
    CHECK(sundial::sun_azimuth(midnight + 24_hours - 1_minutes) > 359.0f);
}

/// Checks the real avatar path: the bar is drawn outside, replaced by question marks without sky
/// view, and does not crash for a sleeping or blind avatar whose sight range is zero. At 1 am under
/// cloud the weather glyphs must cover exactly the sky between what the avatar sees and what they
/// would see without the weather, scaled to the bar: the line of sight distance, not the light
/// level.
TEST_CASE("sundial_text_for_avatar", "[sundial][weather]") {
    clear_all_state();
    avatar& ava = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    get_weather().weather_id = weather_type_id("clear");
    set_time(sunrise(calendar::turn_zero + 1_days) + 6_hours);
    g->reset_light_level();
    ava.recalc_sight_limits();

    const auto outside = sundial::text(ava, 21);
    CHECK(outside.find('?') == std::string::npos);
    CHECK(plain(outside).size() >= 21);

    // At night under cloud the avatar sees a few tiles of the 60 or so possible in daylight.
    constexpr int width = 35;
    constexpr int cells = width - 2;
    // A full moon gives the most light for the cloud to take away.
    auto night = calendar::turn_zero + 1_days + 1_hours;
    for (int days = 0; days < 100 && get_moon_phase(night) != MOON_FULL; days++) {
        night += 1_days;
    }
    REQUIRE(get_moon_phase(night) == MOON_FULL);
    get_weather().weather_id = weather_type_id("cloudy");
    set_time(night);
    g->reset_light_level();
    get_map().build_map_cache(0);
    ava.recalc_sight_limits();
    const int range_day = std::
        min(ava.sight_range(static_cast<int>(default_daylight_level())), ava.unimpaired_range());
    const int range =
        std::min(ava.sight_range(get_map().ambient_light_at(ava.bub_pos())), range_day);
    const int range_ideal = std::min(
        ava.sight_range(
            static_cast<int>(std::max(sunlight(calendar::turn), LIGHT_AMBIENT_MINIMAL))),
        range_day);
    REQUIRE(range_day > 0);
    REQUIRE(range < range_ideal);
    const auto night_bar = plain(sundial::text(ava, width));
    const int expected_weather_cells = range_ideal * cells / range_day - range * cells / range_day;
    CHECK(std::ranges::count(night_bar, '~') == expected_weather_cells);
    set_time(sunrise(calendar::turn_zero + 1_days) + 6_hours);
    get_weather().weather_id = weather_type_id("clear");
    g->reset_light_level();
    ava.recalc_sight_limits();

    // Asleep, sight_max is 0 and so is the daylight range; this used to divide by zero upstream.
    ava.add_effect(effect_sleep, 1_hours, bodypart_str_id::NULL_ID(), 1, true, true);
    REQUIRE(ava.in_sleep_state());
    ava.recalc_sight_limits();
    REQUIRE(ava.unimpaired_range() == 0);
    CHECK(sundial::text(ava, 21) == "[???????????????????]");
    ava.remove_effect(effect_sleep);

    // Blindness has the same effect.
    ava.add_effect(effect_blind, 1_hours, bodypart_str_id::NULL_ID(), 1, true, true);
    ava.recalc_sight_limits();
    REQUIRE(ava.unimpaired_range() == 0);
    CHECK(sundial::text(ava, 21) == "[???????????????????]");
    ava.remove_effect(effect_blind);
    ava.recalc_sight_limits();

    g->place_player(tripoint_bub_ms(60, 60, -1));
    CHECK(sundial::text(ava, 21) == "[???????????????????]");
}
