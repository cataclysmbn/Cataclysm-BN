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

/// Remove all color tags, one string per cell for ASCII and multi-byte alike.
auto plain(const std::string& bar) -> std::string { return remove_color_tags(bar); }

} // namespace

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

TEST_CASE("sundial_places_sun_and_moon_opposite_each_other", "[sundial]") {
    auto sky = make_sky();
    sky.range = 0;
    sky.range_ideal = 0;
    sky.phase = MOON_FULL;
    sky.time = sundial::time_of_day::twilight;

    // 9 cells of sky, 40 degrees each: the moon is at azimuth 0, the first cell.
    CHECK(plain(sundial::render(sky)) == "[●   _    ]");

    // Sunrise is azimuth 80, cell 2, so the moon is at azimuth 280, cell 6.
    sky.sun_azimuth_deg = 80.0f;
    CHECK(plain(sundial::render(sky)) == "[  _   ●  ]");
}

TEST_CASE("sundial_omits_moon_by_day_and_sun_by_night", "[sundial]") {
    auto sky = make_sky();
    sky.range = 0;
    sky.range_ideal = 0;
    sky.phase = MOON_FULL;
    sky.time = sundial::time_of_day::day;
    CHECK(plain(sundial::render(sky)) == "[    *    ]");

    sky.time = sundial::time_of_day::night;
    CHECK(plain(sundial::render(sky)) == "[●        ]");
}

/// Checks sky the main light source lights is highlighted in proportion to LOS distance and the
/// part the weather hides is drawn with the weather glyph instead.
TEST_CASE("sundial_marks_sky_hidden_by_weather", "[sundial]") {
    auto sky = make_sky();
    sky.time = sundial::time_of_day::twilight;
    sky.weather_glyph = "~";
    // The viewer sees as far as possible, so all of the sky is highlighted.
    CHECK(sundial::render(sky)
          == "[<color_h_white>○   </color><color_h_red>_</color><color_h_white>    </color>]");

    // Pretend weather cuts vision from 60 to 30: see c_white "~" clouds replacing sky.
    sky.range = 30;
    CHECK(
        sundial::render(sky)
        == "[<color_c_white>~~</color><color_h_white>  </color><color_h_red>_</color><color_h_white> </color><color_c_white>~~~</color>]");

    // At night the moon light is highlighted with a yellow background instead of sun's white.
    sky.range = 60;
    sky.time = sundial::time_of_day::night;
    CHECK(sundial::render(sky) == "[<color_c_white_yellow>○        </color>]");
}

TEST_CASE("sundial_draws_sun_glyph_and_weather_glyph", "[sundial]") {
    auto sky = make_sky();
    sky.range = 30;
    sky.sun_glyph = "S";
    sky.weather_glyph = "+";
    CHECK(
        sundial::render(sky)
        == "[<color_c_white>++</color><color_h_white>  </color><color_h_yellow>S</color><color_h_white> </color><color_c_white>+++</color>]");
}

TEST_CASE("sun_azimuth_follows_time_of_day", "[sundial]") {
    const time_point midnight = calendar::turn_zero + 1_days;
    CHECK(sundial::sun_azimuth(midnight) == Approx(0.0f));
    CHECK(sundial::sun_azimuth(midnight + 6_hours) == Approx(90.0f));
    CHECK(sundial::sun_azimuth(midnight + 12_hours) == Approx(180.0f));
    CHECK(sundial::sun_azimuth(midnight + 24_hours - 1_minutes) > 359.0f);
}

/// Checks the sundial using a real avatar.
TEST_CASE("sundial_text_for_avatar", "[sundial][weather]") {
    clear_all_state();
    avatar& ava = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    get_weather().weather_id = weather_type_id("clear");
    set_time(sunrise(calendar::turn_zero + 1_days) + 6_hours);
    g->reset_light_level();
    ava.recalc_sight_limits();

    const auto outside = sundial::text(ava, 21);
    CHECK(plain(outside) == "[         ☼         ]");
    CHECK(
        outside
        == "[<color_h_white>         </color><color_h_yellow>☼</color><color_h_white>         </color>]");
    CHECK(plain(outside).size() >= 21);
    constexpr int width = 35;
    constexpr int cells = width - 2;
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
    CHECK(night_bar == "[         ~~~~~~~~~~~~~~~~~       ]");
    set_time(sunrise(calendar::turn_zero + 1_days) + 6_hours);
    get_weather().weather_id = weather_type_id("clear");
    g->reset_light_level();
    ava.recalc_sight_limits();

    // Asleep, sight_max is 0 and so is the daylight range.
    ava.add_effect(effect_sleep, 1_hours, bodypart_str_id::NULL_ID(), 1, true, true);
    REQUIRE(ava.in_sleep_state());
    ava.recalc_sight_limits();
    REQUIRE(ava.unimpaired_range() == 0);
    CHECK(sundial::text(ava, 21) == "[???????????????????]");
    ava.remove_effect(effect_sleep);

    g->place_player(tripoint_bub_ms(60, 60, -1));
    CHECK(sundial::text(ava, 21) == "[???????????????????]");
}
