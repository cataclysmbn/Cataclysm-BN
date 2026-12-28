#include "cata_utility.h"
#include "catch/catch.hpp"
#include "state_helpers.h"
#include "type_id.h"
#include "units/speed.h"
#include "weather/ambient_volume.h"
#include "weather/weather.h"

/// Checks the background noise that monsters, NPCs and gapi.make_sound use. The base is 35 dB above
/// ground and 25 dB underground. Rain adds 12 dB outdoors, and twice that indoors because of the
/// noise on the roof. A 10 m/s wind adds 22 dB outdoors only. Underground there is no weather.
/// Values are in mdB, so 35 dB is 3500.
TEST_CASE("ambient_volume_depends_on_weather_and_place", "[sound][weather]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& weather = get_weather();

    weather.weather_id = weather_type_id("clear");
    weather.windspeed = units::from_kmh(0);
    const auto calm = get_ambient_volumes();
    CHECK(calm.at(0, false) == 3500);
    CHECK(calm.at(0, true) == 3500);
    CHECK(calm.at(-1, false) == 2500);

    weather.weather_id = weather_type_id("rain");
    weather.windspeed = units::from_kmh(36);
    REQUIRE(weather.weather_id->sound_attn == 4);
    const auto storm = get_ambient_volumes();
    CHECK(storm.at(0, false) == 6900);
    CHECK(storm.at(0, true) == 5900);
    CHECK(storm.at(-1, true) == 2500);
}
