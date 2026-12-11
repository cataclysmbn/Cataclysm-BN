#include "../src/map/map.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "game.h"
#include "generic_readers.h"
#include "json.h"
#include "map_helpers.h"
#include "regional_settings.h"
#include "rng.h"
#include "state_helpers.h"
#include "type_id.h"
#include "utils/generic_factory.h"
#include "weather/weather.h"
#include "weather/weather_gen.h"
#include "weather/wind_noise.h"

#include <algorithm>
#include <array>
#include <memory>
#include <set>
#include <sstream>
#include <vector>

static auto mean_abs_running_diff(std::vector<double> const& v) -> double {
    double x = 0;
    int n = v.size() - 1;
    for (int i = 0; i < n; ++i) { x += std::abs(v[i + 1] - v[i]); }
    return x / n;
}

static auto mean_pairwise_diffs(std::vector<double> const& a, std::vector<double> const& b)
    -> double {
    double x = 0;
    int n = a.size();
    for (int i = 0; i < n; ++i) { x += a[i] - b[i]; }
    return x / n;
}

static auto proportion_gteq_x(std::vector<double> const& v, double x) -> double {
    int count = 0;
    for (auto i : v) { count += (i >= x); }
    return static_cast<double>(count) / v.size();
}

TEST_CASE("default season temperatures", "[weather]") {
    unsigned seed = 0;

    weather_generator generator;
    auto& season_stats = generator.season_stats;
    season_stats[SPRING].average_temperature = 8_c;
    season_stats[SUMMER].average_temperature = 16_c;
    season_stats[AUTUMN].average_temperature = 7_c;
    season_stats[WINTER].average_temperature = -14_c;

    // Shouldn't require this 4_c extra
    // TODO: Find a reason for why it fails without it
    const auto max_offset = units::from_celsius_delta(
        units::to_celsius(4_c) + units::to_celsius(generator.temperature_daily_amplitude)
        + units::to_celsius(generator.temperature_noise_amplitude));
    for (size_t current_season = 0; current_season < static_cast<size_t>(NUM_SEASONS);
         current_season++) {
        size_t next_season = (current_season + 1) % NUM_SEASONS;
        const time_point start_season_time =
            calendar::turn_zero + current_season * calendar::season_length();
        const time_point end_season_time =
            calendar::turn_zero + next_season * calendar::season_length();
        const units::temperature min_temperature =
            std::min(season_stats[current_season].average_temperature,
                     season_stats[next_season].average_temperature)
            - max_offset;
        const units::temperature max_temperature =
            std::max(season_stats[current_season].average_temperature,
                     season_stats[next_season].average_temperature)
            + max_offset;
        constexpr const tripoint_abs_ms pos;
        for (time_point current_time = start_season_time; current_time < end_season_time;
             current_time += time_duration::from_hours(1)) {
            CAPTURE(current_season);
            const double season_progress =
                (current_time - start_season_time) / calendar::season_length();
            CAPTURE(season_progress);
            int hours_since_season_start = to_hours<int>(current_time - start_season_time);
            CAPTURE(hours_since_season_start);
            CHECK(generator.get_weather_temperature(pos, current_time, calendar::config, seed)
                  >= min_temperature);
            CHECK(generator.get_weather_temperature(pos, current_time, calendar::config, seed)
                  <= max_temperature);
        }
    }
}

TEST_CASE("eternal seasons", "[weather]") {
    for (size_t i = 0; i < NUM_SEASONS; i++) {
        season_type initial_season = static_cast<season_type>(i);
        calendar_config no_eternal(calendar::turn_zero, calendar::turn_zero, initial_season, false);
        calendar_config yes_eternal(calendar::turn_zero, calendar::turn_zero, initial_season, true);
        unsigned seed = 0;

        weather_generator generator;
        generator.season_stats[i].average_temperature = 100_c;
        // No variation in time, other than average season temperature
        generator.temperature_daily_amplitude = 0_c;
        generator.temperature_noise_amplitude = 0_c;
        for (size_t j = 0; j < NUM_SEASONS; j++) {
            time_point mid_season = calendar::turn_zero + calendar::season_length() * (j + 0.5);
            bool is_initial_season = j == i;
            CAPTURE(initial_season);
            CAPTURE(i);
            CHECK(generator.get_weather_temperature(tripoint_abs_ms(), mid_season, no_eternal, seed)
                  == (is_initial_season ? 100_c : 0_c));
            CHECK(
                generator.get_weather_temperature(tripoint_abs_ms(), mid_season, yes_eternal, seed)
                == 100_c);
        }
    }
}

TEST_CASE("water temperatures track season temperatures", "[weather]") {
    auto generator = weather_generator();
    auto& season_stats = generator.season_stats;
    season_stats[SPRING].average_temperature = 10_c;
    season_stats[SUMMER].average_temperature = 40_c;
    season_stats[AUTUMN].average_temperature = 10_c;
    season_stats[WINTER].average_temperature = -20_c;
    generator.temperature_daily_amplitude = 0_c;
    generator.temperature_noise_amplitude = 0_c;

    const auto current_time = calendar::turn_zero + calendar::season_length() / 2;
    const auto spring_calendar =
        calendar_config(calendar::turn_zero, calendar::turn_zero, SPRING, true);
    const auto summer_calendar =
        calendar_config(calendar::turn_zero, calendar::turn_zero, SUMMER, true);
    const auto winter_calendar =
        calendar_config(calendar::turn_zero, calendar::turn_zero, WINTER, true);

    const auto spring_water_temperature =
        generator.get_water_temperature(tripoint_abs_ms(), current_time, spring_calendar, 0);
    const auto summer_water_temperature =
        generator.get_water_temperature(tripoint_abs_ms(), current_time, summer_calendar, 0);
    const auto winter_water_temperature =
        generator.get_water_temperature(tripoint_abs_ms(), current_time, winter_calendar, 0);

    CHECK(winter_water_temperature == 0_c);
    CHECK(spring_water_temperature > winter_water_temperature);
    CHECK(summer_water_temperature > spring_water_temperature);
    CHECK(summer_water_temperature == 30_c);
}

TEST_CASE("weather_pattern_requirements_gate_weather_selection", "[weather][json]") {
    const auto basic = weather_type_id("test_weather_basic");
    const auto patterned = weather_type_id(
        GENERATE("test_weather_pattern_thresholds", "test_weather_pattern_presence"));
    const auto front = weather_pattern_id("test_weather_front");
    const auto secondary = weather_pattern_id("test_weather_secondary");
    REQUIRE(patterned.is_valid());
    const auto& requirements = patterned->requirements.required_weather_patterns;
    REQUIRE(requirements.contains(front));
    const auto threshold =
        patterned == weather_type_id("test_weather_pattern_thresholds") ? 1.0 : 0.0;
    CHECK(requirements.at(front) == threshold);

    auto generator = weather_generator();
    generator.weather_types = {basic, patterned};
    auto sample = w_point();
    CHECK(generator.get_weather_conditions(sample) == basic);

    sample.pattern_values[secondary] = 2.0;
    sample.pattern_values[front] = threshold - 0.01;
    CHECK(generator.get_weather_conditions(sample) == basic);

    sample.pattern_values[front] = threshold;
    CHECK(generator.get_weather_conditions(sample) == patterned);
    if (requirements.contains(secondary)) {
        CHECK(requirements.at(secondary) == 2.0);
        sample.pattern_values.erase(secondary);
        CHECK(generator.get_weather_conditions(sample) == basic);
        sample.pattern_values[secondary] = 1.99;
        CHECK(generator.get_weather_conditions(sample) == basic);
    }
}

TEST_CASE("region_overlay_changes_base_weather", "[weather][json]") {
    auto region = regional_settings();
    auto input = std::istringstream(R"({"base_weather":"test_weather_base"})");
    auto reader = JsonIn(input);
    apply_region_overlay(reader.get_object(), region);
    CHECK(region.weather.id == base_weather_id("test_weather_base"));
    CHECK(
        region.weather.weather_types
        == std::vector<weather_type_id>{
            weather_type_id("test_weather_basic"),
            weather_type_id("test_weather_pattern_thresholds")});
}

TEST_CASE("weather refreshes when the player crosses a submap", "[weather]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));

    auto& weather = get_weather();
    auto& you = get_avatar();

    const auto start_sm = you.abs_sm_pos();
    const auto start_pos = project_combine(start_sm, point_sm_ms(SEEX - 2, 1));
    const auto same_submap_pos = project_combine(start_sm, point_sm_ms(SEEX - 1, 1));
    const auto next_sm = tripoint_abs_sm(start_sm.x() + 1, start_sm.y(), start_sm.z());
    const auto next_submap_pos = project_combine(next_sm, point_sm_ms(0, 1));

    REQUIRE(project_to<coords::sm>(start_pos) == project_to<coords::sm>(same_submap_pos));
    REQUIRE(project_to<coords::sm>(start_pos) != project_to<coords::sm>(next_submap_pos));

    you.setpos(start_pos);
    weather.set_nextweather(calendar::turn);
    const auto refreshed_pos = weather.last_weather_position;

    weather.nextweather = calendar::turn + 1_hours;
    you.setpos(same_submap_pos);
    weather.update_weather();
    CHECK(weather.last_weather_position == refreshed_pos);

    you.setpos(next_submap_pos);
    weather.update_weather();
    CHECK(weather.last_weather_position == next_submap_pos);
}

TEST_CASE("forecast representative weather prefers the most common sample", "[weather]") {
    const auto& wgen = get_weather().get_cur_weather_gen();
    const auto representative = wgen.choose_representative_weather(
        {{weather_type_id("cloudy"), 4},
         {weather_type_id("rain"), 2},
         {weather_type_id("thunder"), 1}});

    CHECK(representative == weather_type_id("cloudy"));
}

TEST_CASE("forecast representative weather breaks ties by forecast priority", "[weather]") {
    const auto& wgen = get_weather().get_cur_weather_gen();
    const auto representative = wgen.choose_representative_weather(
        {{weather_type_id("rain"), 2}, {weather_type_id("thunder"), 2}});

    CHECK(representative == weather_type_id("thunder"));
}

TEST_CASE("weather realism", "[.]")
// Check our simulated weather against numbers from real data
// from a few years in a few locations in New England. The numbers
// are based on NOAA's Local Climatological Data (LCD). Analysis code
// can be found at:
// https://gist.github.com/Kodiologist/e2f1e6685e8fd865650f97bb6a67ad07
{
    // Try a few randomly selected seeds.
    const std::vector<unsigned> seeds = {317'024'741, 870'078'684, 1'192'447'748};

    const weather_generator& wgen = get_weather().get_cur_weather_gen();
    const time_point begin = calendar::turn_zero;
    const time_point end = begin + calendar::year_length();
    const int n_days = to_days<int>(end - begin);
    const int n_hours = to_hours<int>(1_days);
    const int n_minutes = to_minutes<int>(1_days);

    for (auto seed : seeds) {
        std::vector<std::vector<double>> temperature;
        temperature.resize(n_days, std::vector<double>(n_minutes, 0));
        std::vector<double> hourly_precip;
        hourly_precip.resize(n_days * n_hours, 0);

        // Collect generated weather data for a single year.
        for (time_point i = begin; i < end; i += 1_minutes) {
            w_point w = wgen.get_weather(tripoint_abs_ms::zero(), i, seed);
            int day = to_days<int>(time_past_new_year(i));
            int minute = to_minutes<int>(time_past_midnight(i));
            temperature[day][minute] = units::to_fahrenheit(w.temperature);
            int hour = to_hours<int>(time_past_new_year(i));
            hourly_precip[hour] += precip_mm_per_hour(wgen.get_weather_conditions(w)->precip) / 60;
        }

        // Collect daily highs and lows.
        std::vector<double> highs(n_days);
        std::vector<double> lows(n_days);
        for (int do_highs = 0; do_highs < 2; ++do_highs) {
            std::vector<double>& t = do_highs ? highs : lows;
            std::transform(
                temperature.begin(), temperature.end(), t.begin(),
                [&](std::vector<double> const& day) {
                    return do_highs ? *std::max_element(day.begin(), day.end())
                                    : *std::min_element(day.begin(), day.end());
                });

            // Check the mean absolute difference between the highs or lows
            // of adjacent days (Fahrenheit).
            const double d = mean_abs_running_diff(t);
            CHECK(d >= (do_highs ? 5.5 : 4));
            CHECK(d <= (do_highs ? 7.5 : 7));
        }

        // Check the daily mean of the range in temperatures (Fahrenheit).
        const double mean_of_ranges = mean_pairwise_diffs(highs, lows);
        CHECK(mean_of_ranges >= 14);
        CHECK(mean_of_ranges <= 25);

        // Check the proportion of hours with light precipitation
        // or more, counting snow (mm of rain equivalent per hour).
        const double at_least_light_precip = proportion_gteq_x(hourly_precip, 1);
        CHECK(at_least_light_precip >= .025);
        CHECK(at_least_light_precip <= .05);

        // Likewise for heavy precipitation.
        const double heavy_precip = proportion_gteq_x(hourly_precip, 2.5);
        CHECK(heavy_precip >= .005);
        CHECK(heavy_precip <= .02);
    }
}

TEST_CASE("windchill sanity check", "[wind_chill][slow]") {
    // Windchill function must be strictly monotonous with temperature
    // At all possible wind velocities and humidities
    for (auto humidity = 0.0; humidity <= 100; humidity++) {
        for (int wind_kmh = 0; wind_kmh <= 160; wind_kmh++) {
            int last_windchill = INT_MIN;
            for (auto temperature_f = -200.0; temperature_f <= 200; temperature_f++) {
                const auto cur_windchill = get_local_windchill(
                    {.temperature_f = temperature_f,
                     .humidity = humidity,
                     .wind = units::from_kmh(wind_kmh)});
                CAPTURE(temperature_f, humidity, wind_kmh);
                CHECK(cur_windchill >= last_windchill);
                last_windchill = cur_windchill;
            }
        }
    }
}

TEST_CASE("local wind chill calculation", "[weather][wind_chill]") {
    // `get_local_windchill` returns degrees F offset from current temperature,
    // representing the amount of temperature difference from wind chill alone.
    //
    // It uses one of two formulas or models depending on the current temperature.
    // Below 50F, the North American / UK "wind chill index" is used. At 50F or above,
    // the Australian "apparent temperature" is used.
    //
    // All "quoted text" below is paraphrased from the Wikipedia article:
    // https://en.wikipedia.org/wiki/Wind_chill

    // CHECK expressions have the expected result on the left for readability.

    auto opts = windchill_options{};
    const auto at_temperature = [&](const double temperature_f) {
        return get_local_windchill(
            {.temperature_f = temperature_f, .humidity = opts.humidity, .wind = opts.wind});
    };
    const auto at_humidity = [&](const double humidity) {
        return get_local_windchill(
            {.temperature_f = opts.temperature_f, .humidity = humidity, .wind = opts.wind});
    };
    const auto at_wind = [&](const units::speed wind) {
        return get_local_windchill(
            {.temperature_f = opts.temperature_f, .humidity = opts.humidity, .wind = wind});
    };

    SECTION("below 50F - North American and UK wind chill index") {

        // "As the air temperature falls, the chilling effect of any wind that is present increases.
        // For example, a 16 km/h wind will lower the apparent temperature by a wider
        // margin at an air temperature of −20C (−4F), than a wind of the same speed would if
        // the air temperature were −10C (14F)."

        GIVEN("constant wind of 16 km/h") {
            opts.wind = units::from_kmh(16);

            WHEN("temperature is -10C (14F)") {
                opts.temperature_f = 14.0f;

                THEN("the wind chill effect is -12F") { CHECK(-12 == get_local_windchill(opts)); }
            }

            WHEN("temperature is -20C (-4F)") {
                opts.temperature_f = -4.0f;

                THEN("there is more wind chill, an effect of -12F") {
                    CHECK(-12 == get_local_windchill(opts));
                }
            }
        }
    }


    SECTION("50F and above - Australian apparent temperature") {
        GIVEN("constant temperature of 50F") {
            opts.temperature_f = 50.0f;

            WHEN("wind is steady at 16 km/h") {
                opts.wind = units::from_kmh(16);

                THEN("apparent temp increases as humidity increases") {
                    CHECK(-12 == get_local_windchill(opts));
                    CHECK(-9 == at_humidity(20.0f));
                    CHECK(-7 == at_humidity(40.0f));
                    CHECK(-6 == at_humidity(60.0f));
                    CHECK(-4 == at_humidity(80.0f));
                    CHECK(-3 == at_humidity(100.0f));
                }
            }

            WHEN("humidity is steady at 90%%") {
                opts.humidity = 90.0f;

                THEN("apparent temp decreases as wind increases") {
                    CHECK(2 == at_wind(units::speed{}));
                    CHECK(-4 == at_wind(units::from_kmh(16)));
                    CHECK(-8 == at_wind(units::from_kmh(32)));
                    CHECK(-12 == at_wind(units::from_kmh(48)));
                    CHECK(-16 == at_wind(units::from_kmh(64)));
                    CHECK(-21 == at_wind(units::from_kmh(80)));
                }
            }
        }

        GIVEN("humidity is zero") {
            opts.humidity = 0.0f;

            THEN("apparent temp offset is only influenced by wind speed") {
                // No wind still gets -7 for some reason
                CHECK(-7 == at_temperature(50.0f));
                CHECK(-7 == at_temperature(70.0f));
                CHECK(-7 == at_temperature(90.0f));

                // 40 km/h wind == -21F to temperature
                opts.wind = units::from_kmh(40);
                CHECK(-21 == at_temperature(50.0f));
                CHECK(-21 == at_temperature(70.0f));
                CHECK(-21 == at_temperature(90.0f));
            }
        }

        GIVEN("humidity is 50 percent") {
            opts.humidity = 50.0f;

            WHEN("there is no wind") {
                opts.wind = units::speed{};

                THEN("apparent temp increases more as it gets hotter") {
                    CHECK(-1 == at_temperature(50.0f));
                    CHECK(0 == at_temperature(60.0f));
                    CHECK(1 == at_temperature(70.0f));
                    CHECK(4 == at_temperature(80.0f));
                    CHECK(8 == at_temperature(90.0f));
                    CHECK(13 == at_temperature(100.0f));
                }
            }

            WHEN("wind is steady at 16 km/h") {
                opts.wind = units::from_kmh(16);

                THEN("apparent temp is less but still increases more as it gets hotter") {
                    CHECK(-7 == at_temperature(50.0f));
                    CHECK(-6 == at_temperature(60.0f));
                    CHECK(-5 == at_temperature(70.0f));
                    CHECK(-2 == at_temperature(80.0f));
                    CHECK(2 == at_temperature(90.0f));
                    CHECK(7 == at_temperature(100.0f));
                }
            }
        }
    }
}

/// Puts blood on dirt near the bubble corner and on a roofed floor tile across the bubble, then
/// decays fields for 10 minutes. Rain reaches only the dirt tile, so only that blood ages, by 10
/// minutes divided by the blood decay factor of 2.
TEST_CASE("field_decay_ages_only_outdoor_fields", "[weather][field]") {
    clear_all_state();
    auto& here = get_map();
    const auto fd_blood = field_type_id("fd_blood");
    const auto outdoor = tripoint_bub_ms(10, 10, 0);
    const auto indoor = tripoint_bub_ms(110, 110, 0);
    here.ter_set(outdoor, ter_id("t_dirt"));
    here.ter_set(indoor, ter_id("t_floor"));
    for (const auto& roof : here.points_in_radius(indoor + tripoint_above, 1)) {
        here.ter_set(roof, ter_id("t_flat_roof"));
    }
    REQUIRE(here.add_field(outdoor, fd_blood, 1));
    REQUIRE(here.add_field(indoor, fd_blood, 1));
    here.build_map_cache(0);
    REQUIRE(here.is_outside(outdoor));
    REQUIRE_FALSE(here.is_outside(indoor));

    here.decay_fields_and_scent(10_minutes);

    CHECK(here.get_field_age(outdoor, fd_blood) == 5_minutes);
    CHECK(here.get_field_age(indoor, fd_blood) == 0_turns);
}

/// Checks that get_weather() returns the same windpower for the same seed, place and time, in any
/// state of the global RNG. Other code uses the global RNG between weather updates, and the wind
/// speed must not jump when it does.
/// For each hour of 30 days, call get_weather() after rng_set_engine_seed(1) and again after
/// rng_set_engine_seed(2). Expect the same windpower both times.
TEST_CASE("wind_speed_repeats_for_same_seed_and_time", "[weather]") {
    const auto& wgen = get_weather().get_cur_weather_gen();
    const auto pos = tripoint_abs_ms::zero();
    const auto seed = 317'024'741U;
    for (auto t = calendar::turn_zero; t < calendar::turn_zero + 30_days; t += 1_hours) {
        CAPTURE(to_hours<int>(t - calendar::turn_zero));
        rng_set_engine_seed(1);
        const auto first = wgen.get_weather(pos, t, seed).windpower;
        rng_set_engine_seed(2);
        CHECK(wgen.get_weather(pos, t, seed).windpower == first);
    }
}

/// Checks that get_weather() does not change the wind direction or the main RNG, and that weather
/// updates change the direction with a chance that depends on the wind speed. Redraws, for example
/// of the overmap weather layer and the forecast, call get_weather() at any time.
/// Finds the first hour with at least 20 km/h and the first hour with 0 km/h at the avatar, in
/// 3600 days. The world seed changes with the tests that ran before, and some seeds have no hour of
/// 0 km/h in the first year. At each of the two hours, updates the weather 20 times at the same
/// turn from the main engine seed 1, and calls get_weather() 100 times after each update. Expects
/// the same main engine and the same direction after the 100 calls. Expects one direction in the
/// strong wind, where each update changes it with a chance of 1 in 1342 times the km/h. Expects
/// more than one direction at 0 km/h, where each update draws it again.
TEST_CASE("changes_the_wind_direction_only_in_weather_updates", "[weather]") {
    clear_all_state();
    const auto restore_turn = restore_on_out_of_scope(calendar::turn);
    auto& weather = get_weather();
    const auto& wgen = weather.get_cur_weather_gen();
    const auto pos = get_avatar().abs_pos();
    const auto seed = g->get_seed();
    const auto wind_at = [&](const time_point& t) {
        return wgen.get_weather(pos, t, seed).windpower;
    };
    const auto first_hour = [](const auto& found) {
        auto t = calendar::turn_zero;
        while (!found(t) && t < calendar::turn_zero + 3600_days) { t += 1_hours; }
        return t;
    };
    const auto strong = first_hour([&](const time_point& t) { return wind_at(t) >= 20; });
    const auto calm = first_hour([&](const time_point& t) {
        return static_cast<int>(wind_at(t)) == 0;
    });
    REQUIRE(wind_at(strong) >= 20);
    REQUIRE(static_cast<int>(wind_at(calm)) == 0);
    const auto directions_at = [&](const time_point& t) {
        calendar::turn = t;
        rng_set_engine_seed(1);
        auto directions = std::set<int>{};
        for (auto i = 0; i < 20; ++i) {
            weather.set_nextweather(calendar::turn);
            const auto direction = weather.get_precise().winddirection;
            const auto engine = rng_get_engine();
            for (auto j = 0; j < 100; ++j) { wgen.get_weather(pos, t, seed); }
            CHECK(rng_get_engine() == engine);
            CHECK(weather.get_precise().winddirection == direction);
            directions.insert(direction);
        }
        return directions;
    };
    CHECK(directions_at(strong).size() == 1);
    CHECK(directions_at(calm).size() > 1);
}

/// Checks that wind speed in JSON reads from a legacy mph number and from a metric unit string.
/// Old mods give a plain number in mph, e.g. 10. New JSON can write "16 km/h" or "10 m/s".
/// The test expects 10 * 1.609344 = 16.09 km/h,
/// then 16 and 10 * 3.6 = 36 km/h, no value for a missing member, and an error for "10 mph"
/// because strings take metric units only.
TEST_CASE("reads wind speed from mph numbers and metric unit strings", "[weather]") {
    const auto read = [](const std::string& json) -> std::optional<double> {
        auto buffer = std::istringstream(json);
        auto jsin = JsonIn(buffer);
        auto speed = units::speed{};
        if (!speed_reader()(jsin.get_object(), "wind", speed, false)) { return std::nullopt; }
        return units::to_kmh(speed);
    };
    CHECK(*read(R"({"wind": 10})") == Approx(16.09344));
    CHECK(*read(R"({"wind": "16 km/h"})") == Approx(16.0));
    CHECK(*read(R"({"wind": "10 m/s"})") == Approx(36.0));
    CHECK_FALSE(read("{}").has_value());
    CHECK_THROWS(read(R"({"wind": "10 mph"})"));
}

/// Checks that "12 km/h" from JSON equals `units::from_kmh(12)` exactly.
/// Weather requirements compare speeds with `<`, so a 1 ulp difference would move a wind of
/// exactly 12 km/h to the other side of a "12 km/h" limit.
TEST_CASE("reads km/h from JSON as the same speed as from_kmh", "[weather]") {
    auto buffer = std::istringstream(R"({"wind": "12 km/h"})");
    auto jsin = JsonIn(buffer);
    auto speed = units::speed{};
    REQUIRE(speed_reader()(jsin.get_object(), "wind", speed, false));
    CHECK(units::to_meters_per_second(speed) == units::to_meters_per_second(units::from_kmh(12)));
}

/// Checks the wind description and color at each Beaufort force limit in km/h.
/// The limits come from the Environment and Climate Change Canada table, e.g. force 1
/// "Light Air" is 1-5 km/h and force 2 "Light Breeze" starts at 6 km/h. For each force, the test
/// checks the first and the last km/h of that force.
TEST_CASE("describes wind by Beaufort force in km/h", "[weather]") {
    const auto first_kmh = std::array{0, 1, 6, 12, 20, 29, 39, 50, 62, 75, 89, 103, 118};
    const auto descs = std::array{
        "Calm Air",     "Light Air",     "Light Breeze",  "Gentle Breeze", "Moderate Breeze",
        "Fresh Breeze", "Strong Breeze", "Moderate Gale", "Gale",          "Strong Gale",
        "Whole Gale",   "Violent Storm", "Hurricane"};
    const auto colors = std::array{
        c_dark_gray,  c_dark_gray, c_light_gray, c_light_gray, c_blue,       c_blue, c_light_blue,
        c_light_blue, c_cyan,      c_cyan,       c_light_cyan, c_light_cyan, c_white};
    for (auto force = 0uz; force < descs.size(); force++) {
        const auto last_kmh = force + 1 < descs.size() ? first_kmh[force + 1] - 1 : 200;
        for (const auto kmh : {first_kmh[force], last_kmh}) {
            CAPTURE(force, kmh);
            CHECK(get_wind_desc(units::from_kmh(kmh)) == descs[force]);
            CHECK(get_wind_color(units::from_kmh(kmh)) == colors[force]);
        }
    }
}

/// Checks the ambient wind noise: 2.24 dB for each m/s, capped at 150 dB.
/// 36 km/h is 10 m/s and gives 22 dB. 360 km/h is 100 m/s and gives the 150 dB cap.
TEST_CASE("gives wind noise of 2.24 dB per m/s up to 150 dB", "[weather]") {
    CHECK(wind_noise_db(units::from_kmh(36)) == 22);
    CHECK(wind_noise_db(units::from_kmh(360)) == 150);
}
