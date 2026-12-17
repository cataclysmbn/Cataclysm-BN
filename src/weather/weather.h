#pragma once

#include "calendar.h"
#include "catalua_sol_fwd.h"
#include "color.h"
#include "coordinates.h"
#include "math/point.h"
#include "pimpl.h"
#include "type_id.h"
#include "units/speed.h"
#include "units_temperature.h"
#include "weather_gen.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

/**
 * @name BODYTEMP
 * Body temperature.
 * Body temperature is stored as real temperature units.
 * Legacy save and JSON values use a scale where 5000u is 37C and 500u is 1C.
 */
///@{
//!< More aggressive cold effects.
static constexpr auto BODYTEMP_FREEZING = 28_c;
//!< This value means frostbite occurs at the warmest temperature of 1C. If changed, the temp_conv
//!< calculation should be reexamined.
static constexpr auto BODYTEMP_VERY_COLD = 31_c;
//!< Frostbite timer will not improve while below this point.
static constexpr auto BODYTEMP_COLD = 34_c;
//!< Normal body temperature.
static constexpr auto BODYTEMP_NORM = 37_c;
//!< Level 1 hotness.
static constexpr auto BODYTEMP_HOT = 40_c;
//!< Level 2 hotness.
static constexpr auto BODYTEMP_VERY_HOT = 43_c;
//!< Level 3 hotness.
static constexpr auto BODYTEMP_SCORCHING = 46_c;
///@}

class Character;
class item;
class map;
struct trap;
struct rl_vec2d;

auto precip_mm_per_hour(precip_class p) -> double;
void handle_bulk_weather_field_decay(const weather_type_id& w, int turns);
void handle_weather_effects(const weather_type_id& w, bool do_decay = true);

/**
 * Weather drawing tracking.
 * Used for redrawing the view coordinates overwritten by the previous frame's animation bits
 * (raindrops, snowflakes, etc,) and to draw this frame's weather animation.
 * @see game::get_player_input
 */
struct weather_printable {
    //!< Weather type in use.
    weather_type_id wtype;
    //!< Coordinates targeted for droplets.
    std::vector<std::pair<int, int>> vdrops;
    //!< Color to draw glyph this animation frame.
    nc_color colGlyph;
    //!< Glyph to draw this animation frame.
    uint32_t cGlyph;
    auto get_symbol() const -> std::string { return utf32_to_utf8(cGlyph); }
};

/**
 * Environmental effects and ramifications of weather.
 * Visibility range changes are done elsewhere.
 */
namespace weather_effect {
void thunder(int intensity);
void lightning(int intensity);
void effect(
    int intensity, time_duration duration, bodypart_str_id bp_id, int effect_intensity,
    const std::string& effect_id_str, const std::string& effect_msg, int effect_msg_frequency,
    int effect_msg_blocked_frequency, game_message_type message_type,
    std::string precipitation_name, std::vector<std::tuple<std::string, int>>);
void morale(
    int intensity, int bonus, int bonus_max, time_duration duration, time_duration decay_start,
    const std::string& morale_id_str, const std::string& morale_msg, int morale_msg_frequency,
    game_message_type message_type);
void wet_player(int amount);
} // namespace weather_effect

struct weather_sum {
    int rain_amount = 0;
    int acid_amount = 0;
    float sunlight = 0.0f;
    /// Sum of wind speed in km/h for each turn.
    int wind_amount = 0;
};

struct omt_weather_override {
    weather_type_id weather = weather_type_id::NULL_ID();
    std::optional<time_point> expires_at = std::nullopt;
};

struct omt_weather_override_options {
    tripoint_abs_omt center = tripoint_abs_omt();
    int radius = 0;
    weather_type_id weather = weather_type_id::NULL_ID();
    std::optional<time_point> expires_at = std::nullopt;
};

namespace weather {
auto is_sheltered(const map& m, const tripoint_bub_ms& p) -> bool;
auto is_in_sunlight(const map& m, const tripoint_bub_ms& p, const weather_type_id& weather) -> bool;
/// True if the sky is visible from `p` or from any adjacent tile, e.g. through a window or door.
/// This is an approximation and does not trace a line of sight to the sky.
auto can_see_sky(const map& m, const tripoint_bub_ms& p) -> bool;
} // namespace weather

auto get_shortdirstring(int angle) -> std::string;

auto get_dirstring(int angle) -> std::string;

auto weather_forecast(const point_abs_sm& abs_sm_pos) -> std::string;

// Returns input value (in Fahrenheit) converted to whatever temperature scale set in options.
//
// If scale is Celsius:    temperature(100) will return "37C"
// If scale is Fahrenheit: temperature(100) will return "100F"
//
// Use the decimals parameter to set number of decimal places returned in string.
auto print_temperature(double fahrenheit, int decimals = 0) -> std::string;
auto print_temperature(units::temperature temperature, int decimals = 0) -> std::string;
auto print_humidity(double humidity, int decimals = 0) -> std::string;
auto print_pressure(double pressure, int decimals = 0) -> std::string;

struct windchill_options {
    /// Air temperature in degrees F.
    double temperature_f = 0;
    /// Relative humidity in percent, from 0 to 100.
    double humidity = 0;
    /// Wind at the body, e.g. from `get_local_windpower`.
    units::speed wind;
};

/// Returns how many degrees F to add to the air temperature to get the felt temperature.
/// Use the Australian apparent temperature from 70 F. Below 70 F, follow the line from that value
/// at 70 F to the lower of that value and the North American wind chill index at 30 F.
/// E.g. 14 F, 0% humidity and 16 km/h give -12.
auto get_local_windchill(const windchill_options& opts) -> int;

auto get_local_humidity(double humidity, const weather_type_id& weather, bool sheltered = false)
    -> int;
struct local_wind_options {
    /// Wind in the open, usually `weather_manager::windspeed` plus the speed of the vehicle at
    /// `location`.
    units::speed windpower;
    /// Overmap terrain at `location`. Halve the wind in a forest.
    oter_id omter;
    /// Add the wind again for each z-level above 0, up to 8 km/h for each level. Divide the wind
    /// by 10 when a `BLOCK_WIND` tile is next to `location` on the side the wind comes from.
    tripoint_abs_ms location;
    /// The direction the wind comes from in degrees, 0 is north.
    int winddirection = 0;
    /// Return 0 when true, e.g. indoors or underground.
    bool sheltered = false;
};

/// Returns the wind at `location`, e.g. for wind chill, wind turbines and the wind meter.
/// E.g. 20 km/h in a forest on z-level 1 gives 10 + 8 = 18 km/h.
auto get_local_windpower(const local_wind_options& opts) -> units::speed;
auto sum_conditions(const time_point& start, const time_point& end, const tripoint_abs_ms& location)
    -> weather_sum;

/**
 * @param it The container item which is to be filled.
 * @param pos The absolute position of the funnel (in the map square system, the one used
 * by the @ref map, but absolute).
 * @param tr The funnel (trap which acts as a funnel).
 */
void retroactively_fill_from_funnel(
    item& it, const trap& tr, const time_point& start, const time_point& end,
    const tripoint_abs_ms& pos);

auto funnel_charges_per_turn(double surface_area_mm2, double rain_depth_mm_per_hour) -> double;

auto convert_wind_to_coord(int angle) -> rl_vec2d;

auto get_wind_arrow(int) -> std::string;

/// Returns the translated Beaufort scale name of a wind, rounded to whole km/h.
/// E.g. 0 km/h gives "Calm Air", 20 km/h gives "Moderate Breeze", 118 km/h and more give
/// "Hurricane".
auto get_wind_desc(units::speed) -> std::string;

/// Returns the sidebar color of a wind with the same km/h limits as `get_wind_desc`.
/// Each color except white covers two Beaufort forces, e.g. dark gray for 0-5 km/h and white
/// from 118 km/h.
auto get_wind_color(units::speed) -> nc_color;
/**
 * Calculates rot per hour at given temperature. Reference in weather_data.cpp
 */
auto get_hourly_rotpoints_at_temp(const units::temperature temp) -> int;

/**
 * Is it warm enough to plant seeds?
 *
 * The first overload is in map-square coords, the second for larger scale
 * queries.
 */
auto warm_enough_to_plant(const tripoint_abs_ms& pos) -> bool;
auto warm_enough_to_plant(const tripoint_abs_omt& pos) -> bool;

auto is_wind_blocker(const tripoint_bub_ms& location) -> bool;

auto current_weather(const tripoint_abs_ms& location, const time_point& t = calendar::turn)
    -> const weather_type_id&;
/**
 * Glare.
 * Causes glare effect to player's eyes if they are not wearing applicable eye protection.
 * @param intensity Level of sun brighthess
 */
void glare(const weather_type_id& w);

/**
 * Amount of sunlight incident at the ground, taking weather and time of day
 * into account.
 */
auto incident_sunlight(const weather_type_id& wtype, const time_point& t = calendar::turn) -> int;

/// Snapshot of the current weather, in the units Lua uses.
struct weather_state {
    weather_type_id weather_id;
    double temperature = 0;   ///< Celsius.
    double temperature_f = 0; ///< Fahrenheit.
    int windspeed = 0;        ///< km/h.
    int winddirection = 0;    ///< Degrees.
    double humidity = 0;
    double pressure = 0;
    bool is_sheltered = false;
};

class weather_manager {
public:
    weather_manager();
    ~weather_manager();

    auto get_cur_weather_gen() const -> const weather_generator&;

    // Updates the temperature and weather pattern
    void update_weather();
    // The air temperature
    units::temperature temperature = 0_c;
    units::temperature water_temperature = 0_c;
    bool lightning_active = false;
    // Weather pattern
    weather_type_id weather_id = weather_type_id::NULL_ID();
    int winddirection = 0;
    /// Wind in the open at ground level, in whole km/h from the weather generator.
    units::speed windspeed;

    std::optional<int> wind_direction_override;
    /// Use this instead of `windspeed` when set, e.g. from the debug menu.
    std::optional<units::speed> windspeed_override;
    weather_type_id weather_override;
    bool eternal_seasons = false;

    auto get_omt_weather_override(
        const tripoint_abs_omt& location, const time_point& when = calendar::turn) const
        -> const weather_type_id*;
    auto has_omt_weather_override(
        const tripoint_abs_omt& location, const time_point& when = calendar::turn) const -> bool;
    auto set_omt_weather_override(const omt_weather_override_options& opts) -> void;
    auto clear_omt_weather_override(const tripoint_abs_omt& center, int radius) -> void;
    auto clear_all_omt_weather_overrides() -> void;

    // not only sets nextweather, but updates weather as well
    void set_nextweather(time_point t);
    // The time at which weather will shift next.
    time_point nextweather;
    tripoint_abs_ms last_weather_position = tripoint_abs_ms::zero();

    /** temperature cache, cleared every turn, sparse map of map tripoints to temperatures */
    mutable std::unordered_map<tripoint_abs_ms, units::temperature> temperature_cache;
    // Returns outdoor or indoor temperature of given location (in local coords).
    auto get_temperature(const tripoint_abs_ms& location) const -> units::temperature;
    // Returns outdoor or indoor temperature of given location
    auto get_temperature(const tripoint_abs_omt& location) const -> units::temperature;
    // Returns water temperature of given location (in local coords).
    auto get_water_temperature(const tripoint_abs_ms& location) const -> units::temperature;
    void clear_temp_cache();

    /// The current weather in the units Lua sees. Source of the `on_weather_changed` and
    /// `on_weather_updated` hook params and of `gapi.get_weather()`.
    auto get_state() const -> weather_state;
    /// Fills the params of both weather hooks: the flat keys mods already use, plus `weather`
    /// (the same `WeatherState` as `gapi.get_weather()`). `old_weather_id` is for
    /// `on_weather_changed` only.
    auto fill_lua_params(
        sol::table& params,
        const std::optional<weather_type_id>& old_weather_id = std::nullopt) const -> void;

    // Get precise weather data
    auto get_precise() const -> const w_point& { return weather_precise; }

    // For use in tests
    void override_humidity(int h) { weather_precise.humidity = h; }

private:
    // Cached weather data
    w_point weather_precise;
    std::unordered_map<point_abs_omt, omt_weather_override> omt_weather_overrides;
    auto is_omt_weather_override_expired(
        const omt_weather_override& override, const time_point& when) const -> bool;
    auto get_next_omt_weather_override_expiration() const -> std::optional<time_point>;
    auto prune_expired_omt_weather_overrides() -> void;
    auto needs_forced_position_refresh(const tripoint_abs_ms& current_pos) const -> bool;
};

auto get_weather() -> weather_manager&;
