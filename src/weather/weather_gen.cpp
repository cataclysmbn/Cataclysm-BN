#include "weather_gen.h"

#include "game/game_constants.h"
#include "math/math_defines.h"
#include "math/point.h"
#include "math/rng.h"
#include "math/simplexnoise.h"
#include "utils/assign.h"
#include "utils/cached_options.h"
#include "utils/cata_utility.h"
#include "utils/fstream_utils.h"
#include "utils/generic_factory.h"
#include "utils/generic_readers.h"
#include "utils/json.h"
#include "weather.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <ostream>
#include <random>
#include <string>

namespace {
constexpr double tau = M_PI * 2;
// Out of 24 hours
constexpr double coldest_hour = 5;

generic_factory<weather_pattern> weather_pattern_factory("weather pattern");
generic_factory<weather_generator> base_weather_factory("base weather");

/// Random factors of the wind formula in get_weather().
struct wind_draws {
    int base_mult;
    int peaks;
    int season_mult;
};

/// Input of get_wind_draws().
struct wind_draw_options {
    /// World seed.
    unsigned seed;
    /// Any time in the hour to draw for.
    time_point time;
    /// `base_wind_distrib_peaks` of the base weather.
    int max_peaks;
};

auto splitmix64(std::uint64_t x) -> std::uint64_t {
    x += 0x9e3779b97f4a7c15;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9;
    x = (x ^ (x >> 27)) * 0x94d049bb133111eb;
    return x ^ (x >> 31);
}

/// Draws the random factors of the wind formula for one hour.
/// Use it in place of the global RNG, so that the random factors change only once per hour and
/// other RNG calls do not change them. The result depends only on the seed and the hour. The global
/// RNG is not read or changed.
/// `base_mult` and `season_mult` are 1 or 2. `peaks` is from the smaller to the larger of 9 and
/// `max_peaks`, both included.
/// Example: with `.max_peaks = 100`, `.time` at `turn_zero + 1_hours` and at
/// `turn_zero + 119_minutes` give the same draws, and `peaks` is from 9 to 100.
auto get_wind_draws(const wind_draw_options& opts) -> wind_draws {
    const auto hour = static_cast<std::uint64_t>(
        to_hours<std::int64_t>(opts.time - calendar::turn_zero));
    const auto h = splitmix64((std::uint64_t{opts.seed} << 32) ^ hour);
    const auto lo = std::min(9, opts.max_peaks);
    const auto hi = std::max(9, opts.max_peaks);
    return {
        .base_mult = 1 + static_cast<int>(h & 1),
        .peaks = lo + static_cast<int>((h >> 2) % static_cast<std::uint64_t>(hi - lo + 1)),
        .season_mult = 1 + static_cast<int>((h >> 1) & 1),
    };
}
} // namespace

weather_generator::weather_generator() = default;
// TODO: Remove this disgusting static variable!
int weather_generator::current_winddir = 1000;

template <> bool string_id<weather_pattern>::is_valid() const {
    return weather_pattern_factory.is_valid(*this);
}

template <> const weather_pattern& string_id<weather_pattern>::obj() const {
    return weather_pattern_factory.obj(*this);
}

template <> bool string_id<weather_generator>::is_valid() const {
    return base_weather_factory.is_valid(*this);
}

template <> const weather_generator& string_id<weather_generator>::obj() const {
    return base_weather_factory.obj(*this);
}

struct weather_gen_common {
    double x;
    double y;
    double z;
    // Awkward name, but better than `cyf`
    double cosine_of_gregorian_year_fraction;
    double year_fraction;
    unsigned modSEED;
    season_type season;
};

static auto get_common_data(
    const point_abs_ms& location, const time_point& t, const calendar_config& calendar_config,
    unsigned seed) -> weather_gen_common {
    weather_gen_common result;
    // Integer x position / widening factor of the Perlin function.
    result.x = location.x() / 2000.0;
    // Integer y position / widening factor of the Perlin function.
    result.y = location.y() / 2000.0;
    // Integer turn / widening factor of the Perlin function.
    result.z = to_days<double>(t - calendar::turn_zero);
    // Limit the random seed during noise calculation, a large value flattens the noise generator to
    // zero Windows has a rand limit of 32768, other operating systems can have higher limits
    result.modSEED = seed % SIMPLEX_NOISE_RANDOM_SEED_LIMIT;
    // Eternal season = midpoint of initial season all the time
    const double year_fraction =
        calendar_config.eternal_season()
            ? (0.25 * static_cast<double>(calendar_config.initial_season()) + 0.125)
            : (time_past_new_year(t) / calendar::year_length());

    result.year_fraction = year_fraction;
    // We add one-eighth to line it up so that +1 is at
    // midwinter and -1 at midsummer. (Cataclysm years
    // start when spring starts. Gregorian years start when
    // winter starts.)
    result.cosine_of_gregorian_year_fraction = std::cos(tau * (year_fraction + .125)); // [-1, 1]
    result.season = season_of_year(t);

    return result;
}

static auto apply_weather_patterns(
    const weather_generator& wg, const weather_gen_common& common, w_point& result) -> void {
    for (const weather_pattern_id& pattern_id : wg.weather_patterns) {
        const weather_pattern& pattern = weather_patterns::get(pattern_id);
        const double noise = raw_noise_4d(
            common.x * pattern.x_scale, common.y * pattern.y_scale, common.z * pattern.z_scale,
            common.modSEED + pattern.seed_offset);
        const double value = pattern.offset + noise * pattern.multiplier;
        result.pattern_values[pattern.id] = value;
        result.humidity += pattern.humidity_mod * value;
        result.pressure += pattern.pressure_mod * value;
        result.windpower += units::to_kmh(pattern.windpower_mod) * value;
        result.temperature += units::multiply_any_unit(pattern.temperature_mod, value);
        if (pattern.acidic && value >= pattern.active_threshold) { result.acidic = true; }
    }
}

static auto season_temp(const weather_generator& wg, double year_fraction) -> units::temperature {
    // Interpolate seasons temperature
    // Scale year_fraction [0, 1) to [0.0, 4.0). So [0.0, 1.0) - spring, [1.0, 2.0) - summer,
    // [2.0, 3.0) - autumn, [3.0, 4.0) - winter.
    const double quadrum = year_fraction * 4;
    const double season_midpoint_quadrum = quadrum - 0.5;
    constexpr auto num_seasons = static_cast<size_t>(season_type::NUM_SEASONS);
    const size_t current_season =
        (static_cast<size_t>(std::floor(season_midpoint_quadrum) + num_seasons)) % num_seasons;
    const size_t next_season = (current_season + 1) % num_seasons;
    // 0 - current season just started, 1 - season just ended (shouldn't actually happen)
    const double t = season_midpoint_quadrum - std::floor(season_midpoint_quadrum);
    return units::multiply_any_unit(wg.season_stats[current_season].average_temperature, 1.0 - t)
         + units::multiply_any_unit(wg.season_stats[next_season].average_temperature, t);
}

static auto weather_temperature_from_common_data(
    const weather_generator& wg, const weather_gen_common& common, const time_point& t)
    -> units::temperature {
    const double x(common.x);
    const double y(common.y);
    const double z(common.z);

    const unsigned modSEED = common.modSEED;
    const double dayFraction = time_past_midnight(t) / 1_days;
    // -1 at coldest_hour, +1 twelve hours later
    const double dayv = std::cos(tau * (dayFraction + .5 - coldest_hour / 24));

    units::temperature season_factor = season_temp(wg, common.year_fraction);
    const double temperature_celsius =
        units::to_celsius<double>(season_factor)
        + dayv * units::to_celsius<double>(wg.temperature_daily_amplitude)
        + raw_noise_4d(x, y, z, modSEED) * units::to_celsius<double>(wg.temperature_noise_amplitude);

    return units::from_celsius(temperature_celsius);
}

auto weather_generator::get_weather_temperature(
    const tripoint_abs_ms& location, const time_point& t, const calendar_config& calendar_config,
    unsigned seed) const -> units::temperature {
    return weather_temperature_from_common_data(
        *this, get_common_data(location.xy(), t, calendar_config, seed), t);
}

auto weather_generator::get_weather(
    const tripoint_abs_ms& location, const time_point& t, unsigned seed) const -> w_point {
    return get_weather(tripoint_abs_ms(location), t, calendar::config, seed);
}

auto weather_generator::get_weather(
    const tripoint_abs_ms& location, const time_point& t, const calendar_config& calendar_config,
    unsigned seed) const -> w_point {
    const weather_gen_common common = get_common_data(location.xy(), t, calendar_config, seed);

    const double x(common.x);
    const double y(common.y);
    const double z(common.z);

    const unsigned modSEED = common.modSEED;
    // +1 in midwinter, -1 in midsummer
    const double cgyf = common.cosine_of_gregorian_year_fraction;
    const season_type season = common.season;

    // Noise factors
    const units::temperature T(weather_temperature_from_common_data(*this, common, t));
    double A(raw_noise_4d(x, y, z, modSEED) * 8.0);
    double W(raw_noise_4d(x / 2.5, y / 2.5, z / 200, modSEED) * 10.0);

    // Humidity variation
    double mod_h = season_stats[static_cast<size_t>(season)].humidity_mod;
    // Relative humidity, a percentage.
    double H = std::min(
        100.,
        std::max(
            0.,
            base_humidity + mod_h
                + 100 * (.15 * -cgyf + raw_noise_4d(x, y, z, modSEED + 101) * .2 * (cgyf + 2))));

    // Pressure
    double P = base_pressure + raw_noise_4d(x, y, z, modSEED + 211) * 10 * (cgyf + 2);

    // Wind power
    const auto d = get_wind_draws({.seed = seed, .time = t, .max_peaks = base_wind_distrib_peaks});
    W = std::max(
        0,
        static_cast<int>(
            units::to_kmh(base_wind) * d.base_mult / std::pow((P + W) / 1014.78, d.peaks)
            + -cgyf * 1.6 / base_wind_season_variation * d.season_mult));
    // Initial static variable
    if (current_winddir == 1000) {
        current_winddir = get_wind_direction(season);
        current_winddir = convert_winddir(current_winddir);
    } else {
        // When wind strength is low, wind direction is more variable
        const auto changedir = one_in(W * 1342);
        if (changedir) {
            current_winddir = get_wind_direction(season);
            current_winddir = convert_winddir(current_winddir);
        }
    }
    const auto wind_desc = get_wind_desc(units::from_kmh(W));
    const double acid_content = base_acid * A;
    auto result = w_point{T, H, P, W, wind_desc, current_winddir, acid_content >= 1.0, {}};
    apply_weather_patterns(*this, common, result);
    result.humidity = std::clamp(result.humidity, 0.0, 100.0);
    result.windpower = std::max(0.0, result.windpower);
    return result;
}

auto weather_generator::get_default_weather() const -> const weather_type_id& {
    return weather_types[0];
}

auto weather_generator::get_bad_weather() const -> const weather_type_id& {
    const weather_type_id* bad_weather = &get_default_weather();
    for (const weather_type_id& wt : weather_types) {
        if (wt->precip == precip_class::heavy) { bad_weather = &wt; }
    }
    return *bad_weather;
}

auto weather_generator::forecast_priority(const weather_type_id& w) const -> int {
    auto it = std::ranges::find(weather_types, w);
    if (it == weather_types.end()) { return -1; }
    return std::distance(weather_types.begin(), it);
}

auto weather_generator::choose_representative_weather(
    const std::map<weather_type_id, int>& sample_counts) const -> const weather_type_id& {
    if (sample_counts.empty()) { return get_default_weather(); }

    namespace ranges = std::ranges;
    const auto best_sample = ranges::max_element(sample_counts, {}, [this](const auto& entry) {
        return std::pair{entry.second, forecast_priority(entry.first)};
    });
    return best_sample->first;
}

auto weather_generator::get_weather_conditions(
    const tripoint_abs_ms& location, const time_point& t, unsigned seed) const
    -> const weather_type_id& {
    w_point w(get_weather(location, t, seed));
    return get_weather_conditions(w);
}

auto weather_generator::get_weather_conditions(const w_point& w) const -> const weather_type_id& {
    w_point wp2 = w;
    const weather_type_id* current_conditions = &weather_type_id::NULL_ID();
    for (const weather_type_id& type : weather_types) {
        const weather_requirements& wrequires = type->requirements;
        weather_requirements rq2 = wrequires;
        bool test_pressure =
            wrequires.pressure_max > w.pressure && wrequires.pressure_min < w.pressure;
        bool test_humidity =
            wrequires.humidity_max > w.humidity && wrequires.humidity_min < w.humidity;
        if ((wrequires.humidity_and_pressure && !(test_pressure && test_humidity))
            || (!wrequires.humidity_and_pressure && !(test_pressure || test_humidity))) {
            continue;
        }
        bool test_temperature =
            wrequires.temperature_max > units::to_fahrenheit(w.temperature)
            && wrequires.temperature_min < units::to_fahrenheit(w.temperature);
        bool test_windspeed =
            wrequires.windpower_max > units::from_kmh(w.windpower)
            && wrequires.windpower_min < units::from_kmh(w.windpower);
        bool test_acidic = !wrequires.acidic || w.acidic;
        const bool test_patterns = std::ranges::all_of(
            wrequires.required_weather_patterns,
            [&w](const std::pair<weather_pattern_id, double>& required_pattern) {
                const auto iter = w.pattern_values.find(required_pattern.first);
                return iter != w.pattern_values.end() && iter->second >= required_pattern.second;
            });
        if (!(test_temperature && test_windspeed && test_acidic && test_patterns)) { continue; }

        if (!wrequires.required_weathers.empty()) {
            if (std::ranges::find(wrequires.required_weathers, *current_conditions)
                == wrequires.required_weathers.end()) {
                continue;
            }
        }

        if (wrequires.time != weather_time_requirement_type::both) {
            bool day = is_day(calendar::turn);
            if ((wrequires.time == weather_time_requirement_type::day && !day)
                || (wrequires.time == weather_time_requirement_type::night && day)) {
                continue;
            }
        }
        current_conditions = &type;
    }
    return current_conditions->obj().id;
}

auto weather_generator::get_wind_direction(const season_type season) const -> int {
    cata_default_random_engine& wind_dir_gen = rng_get_engine();
    // Assign chance to angle direction
    if (season == SPRING) {
        std::discrete_distribution<int>
            distribution{3, 3, 5, 8, 11, 10, 5, 2, 5, 6, 6, 5, 8, 10, 8, 6};
        return distribution(wind_dir_gen);
    } else if (season == SUMMER) {
        std::discrete_distribution<int>
            distribution{3, 4, 4, 8, 8, 9, 8, 3, 7, 8, 10, 7, 7, 7, 5, 3};
        return distribution(wind_dir_gen);
    } else if (season == AUTUMN) {
        std::discrete_distribution<int>
            distribution{4, 6, 6, 7, 6, 5, 4, 3, 5, 6, 8, 8, 10, 10, 8, 5};
        return distribution(wind_dir_gen);
    } else if (season == WINTER) {
        std::discrete_distribution<int>
            distribution{5, 3, 2, 3, 2, 2, 2, 2, 4, 6, 10, 8, 12, 19, 13, 9};
        return distribution(wind_dir_gen);
    } else {
        return 0;
    }
}

auto weather_generator::convert_winddir(const int inputdir) const -> int {
    // Convert from discrete distribution output to angle
    float finputdir = inputdir * 22.5;
    return static_cast<int>(finputdir);
}

auto weather_generator::get_water_temperature(
    const tripoint_abs_ms& location, const time_point& time, const calendar_config& calendar_config,
    unsigned seed) const -> units::temperature {
    // Instead of using a realistic model, we'll just smooth out air temperature
    // Smooth out both in time and intensity
    // And add caps - it must stay liquid water
    constexpr std::array<std::pair<time_duration, double>, 7> measurement_weights = {
        {{7_days, 0.1},
         {7_days + 12_hours, 0.1},
         {3_days, 0.2},
         {3_days + 12_hours, 0.2},
         {1_days, 0.2},
         {0_days + 12_hours, 0.2},
         {0_days, 0.1}}};
    const units::temperature weighted_avg = std::accumulate(
        measurement_weights.begin(), measurement_weights.end(), 0_c,
        [this, location, time, seed,
         calendar_config](units::temperature acc, const std::pair<time_duration, double>& pr) {
            units::temperature weather_temperature =
                get_weather_temperature(location, time - pr.first, calendar_config, seed);
            return acc + multiply_any_unit(weather_temperature, pr.second);
        });
    // Rescale the range:
    // For avg air temp<-10C, water is 0C
    // For avg air temp> 30C, water is 30C
    // logarithmic_range smoothing for the in-between
    constexpr int lower_limit = units::to_millidegree_celsius(-10_c);
    constexpr int upper_limit = units::to_millidegree_celsius(30_c);
    const int weighted_average_celsius = units::to_millidegree_celsius(weighted_avg);
    const auto cold_factor = logarithmic_range(lower_limit, upper_limit, weighted_average_celsius);
    return multiply_any_unit(0_c, cold_factor) + multiply_any_unit(30_c, 1 - cold_factor);
}

void weather_generator::test_weather(unsigned seed = 1000) const {
    // Outputs a Cata year's worth of weather data to a CSV file.
    // Usage:
    // weather_generator WEATHERGEN; // Instantiate the class.
    // WEATHERGEN.test_weather(); // Runs this test.
    write_to_file(
        "weather.output",
        [&](std::ostream& testfile) {
            testfile << "|;year;season;day;hour;minute;temperature(F);humidity(%);pressure(mB);"
                        "weatherdesc;windspeed(km/h);winddirection"
                     << '\n';

            const time_point begin = calendar::turn;
            const time_point end = begin + 2 * calendar::year_length();
            for (time_point i = begin; i < end; i += 20_minutes) {
                w_point w = get_weather(tripoint_abs_ms::zero(), i, seed);
                const weather_type_id& conditions = get_weather_conditions(w);

                int year =
                    to_turns<int>(i - calendar::turn_zero) / to_turns<int>(calendar::year_length())
                    + 1;
                const int hour = hour_of_day<int>(i);
                const int minute = minute_of_hour<int>(i);
                int day;
                if (calendar::eternal_season()) {
                    day = to_days<int>(time_past_new_year(i));
                } else {
                    day = day_of_season<int>(i);
                }
                testfile << "|;" << year << ";" << season_of_year(i) << ";" << day << ";" << hour
                         << ";" << minute << ";" << w.temperature << ";" << w.humidity << ";"
                         << w.pressure << ";" << conditions->name << ";" << w.windpower << ";"
                         << w.winddirection << '\n';
            }
        },
        "weather test file");
}

inline auto maybe_temperature_reader(
    const JsonObject& jo, const std::string& member_name, units::temperature& member,
    bool was_loaded) -> bool {
    try {
        return temperature_reader()(jo, member_name, member, was_loaded);
    } catch (const JsonError&) {
        int legacy_value;
        if (!jo.read(member_name, legacy_value)) { return false; }
        member = units::from_celsius(legacy_value);
    }
    return true;
}

auto weather_pattern::load(const JsonObject& jo, const std::string& /*src*/) -> void {
    mandatory(jo, was_loaded, "id", id);
    optional(jo, was_loaded, "x_scale", x_scale, 1.0);
    optional(jo, was_loaded, "y_scale", y_scale, 1.0);
    optional(jo, was_loaded, "z_scale", z_scale, 1.0);
    optional(jo, was_loaded, "seed_offset", seed_offset, 0);
    optional(jo, was_loaded, "multiplier", multiplier, 1.0);
    optional(jo, was_loaded, "offset", offset, 0.0);
    optional(jo, was_loaded, "humidity_mod", humidity_mod, 0.0);
    optional(jo, was_loaded, "pressure_mod", pressure_mod, 0.0);
    optional(jo, was_loaded, "windpower_mod", windpower_mod, speed_reader(), units::speed{});
    assign(jo, "temperature_mod", temperature_mod);
    optional(jo, was_loaded, "active_threshold", active_threshold, 0.0);
    optional(jo, was_loaded, "acidic", acidic, false);
}

void weather_pattern::check() const {
    if (x_scale == 0.0 || y_scale == 0.0 || z_scale == 0.0) {
        debugmsg("Weather pattern %s has a zero noise scale", id.c_str());
    }
}

auto weather_generator::load(const JsonObject& jo, const std::string& /*src*/) -> void {
    static const std::array<std::pair<std::string, int>, NUM_SEASONS> legacy_temp_id_values = {{
        {"spring_temp_manual_mod", 0},
        {"summer_temp_manual_mod", 10},
        {"autumn_temp_manual_mod", 0},
        {"winter_temp_manual_mod", -15},
    }};
    static const std::array<std::string, NUM_SEASONS> season_temp_ids =
        {"spring_temp", "summer_temp", "autumn_temp", "winter_temp"};
    static const std::array<std::string, NUM_SEASONS> season_humidity_ids =
        {"spring_humidity_manual_mod", "summer_humidity_manual_mod", "autumn_humidity_manual_mod",
         "winter_humidity_manual_mod"};

    mandatory(jo, was_loaded, "id", id);

    const bool has_legacy_temperature_settings =
        jo.has_member("base_temperature")
        || std::ranges::any_of(legacy_temp_id_values, [&jo](const auto& member) {
               return jo.has_member(member.first);
           });
    // Handling legacy temperature settings
    // Don't handle legacy settings in strict mode, let it error
    if (!json_report_strict && has_legacy_temperature_settings) {
        const float base_temp = jo.get_float("base_temperature", 0.0);
        for (size_t i = 0; i < season_temp_ids.size(); i++) {
            season_stats[i].average_temperature = units::from_celsius(
                base_temp + jo.get_int(legacy_temp_id_values[i].first, 0)
                + legacy_temp_id_values[i].second);
        }
    }
    // Reading temperature settings
    for (size_t i = 0; i < season_temp_ids.size(); i++) {
        maybe_temperature_reader(jo, season_temp_ids[i], season_stats[i].average_temperature, false);
        assign(jo, season_humidity_ids[i], season_stats[i].humidity_mod);
    }

    // Reading other weather settings.
    optional(jo, was_loaded, "base_humidity", base_humidity, 50.0);
    optional(jo, was_loaded, "base_pressure", base_pressure, 0.0);
    optional(jo, was_loaded, "base_acid", base_acid, 0.0);
    optional(jo, was_loaded, "base_wind", base_wind, speed_reader(), units::speed{});
    optional(jo, was_loaded, "base_wind_distrib_peaks", base_wind_distrib_peaks, 0);
    optional(jo, was_loaded, "base_wind_season_variation", base_wind_season_variation, 0);

    if (!assign(jo, "temperature_daily_amplitude", temperature_daily_amplitude) && !was_loaded) {
        temperature_daily_amplitude = 5_c;
    }
    if (!assign(jo, "temperature_noise_amplitude", temperature_noise_amplitude) && !was_loaded) {
        temperature_noise_amplitude = 8_c;
    }

    optional(jo, was_loaded, "weather_types", weather_types, auto_flags_reader<weather_type_id>{});
    if (weather_types.empty()) {
        jo.throw_error("expected at least 1 weather type", "weather_types");
    }
    optional(jo, was_loaded, "weather_patterns", weather_patterns,
             auto_flags_reader<weather_pattern_id>{});
}

void weather_generator::check() const {
    for (const weather_type_id& weather_type : weather_types) {
        if (!weather_type.is_valid()) {
            debugmsg("Base weather %s references invalid weather type %s", id.c_str(),
                     weather_type.c_str());
        }
    }
    for (const weather_pattern_id& weather_pattern : weather_patterns) {
        if (!weather_pattern.is_valid()) {
            debugmsg("Base weather %s references invalid weather pattern %s", id.c_str(),
                     weather_pattern.c_str());
        }
    }
}

const weather_pattern& weather_patterns::get(const weather_pattern_id& id) {
    return weather_pattern_factory.obj(id);
}

void weather_patterns::load(const JsonObject& jo, const std::string& src) {
    weather_pattern_factory.load(jo, src);
}

void weather_patterns::finalize_all() { weather_pattern_factory.finalize(); }

void weather_patterns::reset() { weather_pattern_factory.reset(); }

void weather_patterns::check_consistency() { weather_pattern_factory.check(); }

const weather_generator& base_weathers::get(const base_weather_id& id) {
    return base_weather_factory.obj(id);
}

void base_weathers::load(const JsonObject& jo, const std::string& src) {
    base_weather_factory.load(jo, src);
}

void base_weathers::finalize_all() { base_weather_factory.finalize(); }

void base_weathers::reset() { base_weather_factory.reset(); }

void base_weathers::check_consistency() { base_weather_factory.check(); }
