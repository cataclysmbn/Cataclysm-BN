#include "catch/catch.hpp"
#include "game/calendar.h"
#include "options_helpers.h"
#include "sdl/sounds.h"
#include "units/units.h"
#include "units/units_serde.h"
#include "units/units_utility.h"
#include "utils/assign.h"
#include "utils/debug.h"
#include "utils/fstream_utils.h"
#include "utils/json.h"
#include "weather/weather.h"

#include <array>
#include <cstdint>
#include <limits>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

static auto parse_volume_quantity(const std::string& json) -> units::volume {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    return read_from_json_string<units::volume>(jsin, units::volume_units);
}

TEST_CASE("units_have_correct_ratios", "[units]") {
    CHECK(1_liter == 1000_ml);
    CHECK(1.0_liter == 1000.0_ml);
    CHECK(1_gram == 1000_milligram);
    CHECK(1.0_gram == 1000.0_milligram);
    CHECK(1_kilogram == 1000_gram);
    CHECK(1.0_kilogram == 1000.0_gram);
    CHECK(1_kJ == 1000_J);
    CHECK(1.0_kJ == 1000.0_J);
    CHECK(1_USD == 100_cent);
    CHECK(1.0_USD == 100.0_cent);
    CHECK(1_kUSD == 1000_USD);
    CHECK(1.0_kUSD == 1000.0_USD);
    CHECK(1_days == 24_hours);
    CHECK(1_hours == 60_minutes);
    CHECK(1_minutes == 60_seconds);

    CHECK(1_J == units::from_joule(1));
    CHECK(1_kJ == units::from_kilojoule(1));

    CHECK(1_seconds == time_duration::from_seconds(1));
    CHECK(1_minutes == time_duration::from_minutes(1));
    CHECK(1_hours == time_duration::from_hours(1));
    CHECK(1_days == time_duration::from_days(1));

    CHECK(M_PI * 1_radians == 1_pi_radians);
    CHECK(2_pi_radians == 360_degrees);
    CHECK(60_arcmin == 1_degrees);

    CHECK(1_c == units::from_celsius(1));
}


TEST_CASE("body_temperature_units_preserve_legacy_body_temperature_scale", "[units][bodytemp]") {
    const auto thresholds = std::to_array<std::pair<units::temperature, int>>({
        {BODYTEMP_FREEZING, 500},
        {BODYTEMP_VERY_COLD, 2000},
        {BODYTEMP_COLD, 3500},
        {BODYTEMP_NORM, 5000},
        {BODYTEMP_HOT, 6500},
        {BODYTEMP_VERY_HOT, 8000},
        {BODYTEMP_SCORCHING, 9500},
    });

    for (const auto& [temperature, legacy] : thresholds) {
        CAPTURE(legacy);
        CHECK(units::to_legacy_bodypart_temp(temperature) == legacy);
        CHECK(units::from_legacy_bodypart_temp(legacy) == temperature);
    }

    const auto hot_delta = BODYTEMP_HOT - BODYTEMP_NORM;
    CHECK(units::to_legacy_bodypart_temp_delta(hot_delta) == 1500);
    CHECK(units::from_legacy_bodypart_temp_delta(1500) == hot_delta);
    CHECK(BODYTEMP_NORM + units::from_legacy_bodypart_temp_delta(1500) == BODYTEMP_HOT);
    CHECK(units::from_legacy_bodypart_temp(5250) == 37.5_c);
    CHECK(units::to_legacy_bodypart_temp(37.5_c) == 5250);
    for (const auto legacy : std::views::iota(-10000, 15001)) {
        CAPTURE(legacy);
        CHECK(units::to_legacy_bodypart_temp(units::from_legacy_bodypart_temp(legacy)) == legacy);
        CHECK(units::to_legacy_bodypart_temp_delta(units::from_legacy_bodypart_temp_delta(legacy))
              == legacy);
    }
}

TEST_CASE("fahrenheit_deltas_preserve_fractional_celsius", "[units][bodytemp]") {
    CHECK(1_f_delta == units::from_millidegree_celsius_delta(555));
    CHECK(units::from_fahrenheit_delta(-1) == units::from_millidegree_celsius_delta(-555));
    CHECK(9_f_delta == 5_c_delta);
    CHECK(units::from_fahrenheit_delta(0) == 0_c_delta);
    CHECK(units::to_fahrenheit_delta(2.5_c_delta) == 4);
    CHECK(units::to_fahrenheit_delta<double>(2.5_c_delta) == Approx(4.5));
    CHECK(units::to_millidegree_celsius_delta(units::from_fahrenheit_delta(0.9)) == Approx(500));
}

TEST_CASE("large_volume_json_round_trip", "[units][volume]") {
    const auto large_volume = units::from_milliliter(
        static_cast<std::int64_t>(std::numeric_limits<int>::max()) + 1);
    const auto serialized_volume = serialize_wrapper([&](JsonOut& jsout) {
        jsout.write(large_volume);
    });

    CHECK(units::from_liter(3000000) == 3000000_liter);
    CHECK(serialized_volume == "\"2147483648 ml\"");
    CHECK(parse_volume_quantity(serialized_volume) == large_volume);
}

static auto parse_energy_quantity(const std::string& json) -> units::energy {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    return read_from_json_string<units::energy>(jsin, units::energy_units);
}

auto parse_sound_quantity(const std::string& json) -> units::sound {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    return read_from_json_string<units::sound>(jsin, units::sound_units);
}

auto assign_sound_quantity(const std::string& json) -> units::sound {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    JsonObject jo = jsin.get_object();
    auto result = 0_dB;
    assign(jo, "volume", result);
    return result;
}

TEST_CASE("sound parsing from JSON", "[units]") {
    CHECK_THROWS(parse_sound_quantity("\"\""));     // empty string
    CHECK_THROWS(parse_sound_quantity("27"));       // not a string at all
    CHECK_THROWS(parse_sound_quantity("\"    \"")); // only spaces
    CHECK_THROWS(parse_sound_quantity("\"27\""));   // no sound unit

    CHECK(parse_sound_quantity("\"100 dB\"") == 100_dB);
    CHECK(assign_sound_quantity("{ \"volume\": \"100 dB\" }") == 100_dB);

    auto legacy_sound = 0_dB;
    const auto warning = capture_debugmsg_during([&legacy_sound]() {
        legacy_sound = assign_sound_quantity("{ \"volume\": 2 }");
    });
    CHECK(warning.find("legacy sound volume values used") != std::string::npos);
    // Legacy sounds increased by 50 so it's above ambient and thus audible
    CHECK(legacy_sound
          == units::from_decibel(approximate_dB_volume_from_legacy_tile_distance_vol(2) + 50));
}

TEST_CASE("energy parsing from JSON", "[units]") {
    CHECK_THROWS(parse_energy_quantity("\"\""));     // empty string
    CHECK_THROWS(parse_energy_quantity("27"));       // not a string at all
    CHECK_THROWS(parse_energy_quantity("\"    \"")); // only spaces
    CHECK_THROWS(parse_energy_quantity("\"27\""));   // no energy unit

    CHECK(parse_energy_quantity("\"1 J\"") == 1_J);
    CHECK(parse_energy_quantity("\"1 kJ\"") == 1_kJ);
    CHECK(parse_energy_quantity("\"+1 J\"") == 1_J);
    CHECK(parse_energy_quantity("\"+1 kJ\"") == 1_kJ);

    CHECK(parse_energy_quantity("\"1 J 1 kJ\"") == 1_J + 1_kJ);
    CHECK(parse_energy_quantity("\"1 kJ -4 J\"") == 1_kJ - 4_J);
}

static auto parse_time_duration(const std::string& json) -> time_duration {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    return read_from_json_string<time_duration>(jsin, time_duration::units);
}

TEST_CASE("time_duration parsing from JSON", "[units]") {
    CHECK_THROWS(parse_time_duration("\"\""));     // empty string
    CHECK_THROWS(parse_time_duration("27"));       // not a string at all
    CHECK_THROWS(parse_time_duration("\"    \"")); // only spaces
    CHECK_THROWS(parse_time_duration("\"27\""));   // no time unit

    CHECK(parse_time_duration("\"1 turns\"") == 1_turns);
    CHECK(parse_time_duration("\"1 minutes\"") == 1_minutes);
    CHECK(parse_time_duration("\"+1 hours\"") == 1_hours);
    CHECK(parse_time_duration("\"+1 days\"") == 1_days);

    CHECK(parse_time_duration("\"1 turns 1 minutes 1 hours 1 days\"")
          == 1_turns + 1_minutes + 1_hours + 1_days);
    CHECK(parse_time_duration("\"1 turns -4 minutes 1 hours -4 days\"")
          == 1_turns - 4_minutes + 1_hours - 4_days);
}

static auto parse_angle(const std::string& json) -> units::angle {
    std::istringstream buffer(json);
    JsonIn jsin(buffer);
    return read_from_json_string<units::angle>(jsin, units::angle_units);
}

TEST_CASE("angle parsing from JSON", "[units]") {
    CHECK_THROWS(parse_angle("\"\""));     // empty string
    CHECK_THROWS(parse_angle("27"));       // not a string at all
    CHECK_THROWS(parse_angle("\"    \"")); // only spaces
    CHECK_THROWS(parse_angle("\"27\""));   // no time unit

    CHECK(parse_angle("\"1 rad\"") == 1_radians);
    CHECK(parse_angle("\"1 °\"") == 1_degrees);
    CHECK(parse_angle("\"+1 arcmin\"") == 1_arcmin);
}

TEST_CASE("angles_to_trig_functions") {
    CHECK(sin(0_radians) == 0);
    CHECK(sin(0.5_pi_radians) == Approx(1));
    CHECK(sin(270_degrees) == Approx(-1));
    CHECK(cos(1_pi_radians) == Approx(-1));
    CHECK(cos(360_degrees) == Approx(1));
    CHECK(units::atan2(0, -1) == 1_pi_radians);
    CHECK(units::atan2(0, 1) == 0_radians);
    CHECK(units::atan2(1, 0) == 90_degrees);
    CHECK(units::atan2(-1, 0) == -90_degrees);
}

TEST_CASE("rounding") {
    CHECK(round_to_multiple_of(0_degrees, 15_degrees) == 0_degrees);
    CHECK(round_to_multiple_of(1_degrees, 15_degrees) == 0_degrees);
    CHECK(round_to_multiple_of(7_degrees, 15_degrees) == 0_degrees);
    CHECK(round_to_multiple_of(8_degrees, 15_degrees) == 15_degrees);
    CHECK(round_to_multiple_of(15_degrees, 15_degrees) == 15_degrees);
    CHECK(round_to_multiple_of(360_degrees, 15_degrees) == 360_degrees);
    CHECK(round_to_multiple_of(-1_degrees, 15_degrees) == 0_degrees);
    CHECK(round_to_multiple_of(-7_degrees, 15_degrees) == 0_degrees);
    CHECK(round_to_multiple_of(-8_degrees, 15_degrees) == -15_degrees);
    CHECK(round_to_multiple_of(-15_degrees, 15_degrees) == -15_degrees);
    CHECK(round_to_multiple_of(-360_degrees, 15_degrees) == -360_degrees);
}
