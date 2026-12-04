#include "../src/map/map.h"
#include "../src/overmap/overmapbuffer.h"
#include "../src/vehicle/vpart_position.h"
#include "activity/player_activity.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "character/avatar_action.h"
#include "character/morale_types.h"
#include "character/player.h"
#include "character/skill.h"
#include "craft/recipe.h"
#include "game/bodypart.h"
#include "game/calendar.h"
#include "game/game.h"
#include "item/item.h"
#include "map/field_type.h"
#include "map_helpers.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "units/units.h"
#include "units/units_temperature.h"
#include "utils/cached_options.h"
#include "utils/cata_utility.h"
#include "utils/hash_utils.h"
#include "weather/weather.h"

#include <array>
#include <list>
#include <memory>
#include <string>

static weather_type_id WEATHER_CLOUDY = weather_type_id("cloudy");

TEST_CASE("floor_clothing_warmth_preserves_partial_volumes", "[bodytemp]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    const auto pos = get_avatar().bub_pos();
    auto& here = get_map();
    CHECK(Character::floor_item_warmth(pos) == 0_c_delta);
    here.add_item_or_charges(pos, item::spawn("test_socks"));
    CHECK(Character::floor_item_warmth(pos) == 0_c_delta);
    here.add_item_or_charges(pos, item::spawn("test_longshirt"));
    CHECK(Character::floor_item_warmth(pos) == units::from_legacy_bodypart_temp_delta(90));
    here.add_item_or_charges(pos, item::spawn("test_hazmat_suit"));
    CHECK(Character::floor_item_warmth(pos) == units::from_legacy_bodypart_temp_delta(16410));
}

TEST_CASE("heat_radiation_sums_visible_sources_across_submaps", "[bodytemp]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    calendar::turn = calendar::turn_zero + 12_hours;
    auto& here = get_map();
    // x = 59 and x = 60 lie in different submaps.
    const auto pos = tripoint_bub_ms(59, 60, 0);
    g->place_player(pos);
    here.add_field(pos + point(2, 0), fd_fire, 2);
    here.ter_set(pos + point(-2, 2), ter_id("t_lava"));
    // Outside the radius of 6.
    here.add_field(pos + point(8, 0), fd_fire, 3);
    // Behind a wall.
    here.ter_set(pos + point(0, -2), ter_id("t_lava"));
    for (auto x = -1; x <= 1; ++x) { here.ter_set(pos + point(x, -1), ter_id("t_rock_wall")); }
    here.invalidate_map_cache(0);
    here.build_map_cache(0);

    // 6 * intensity^2 / distance per visible source.
    CHECK(get_heat_radiation(pos, false) == 6 * 2 * 2 / 2 + 6 * 3 * 3 / 2);
    CHECK(get_heat_radiation(pos, true) == 3);
    const auto other = pos + point(1, 1);
    CHECK(get_heat_radiation(other, false) == 6 * 2 * 2 / 1 + 6 * 3 * 3 / 3);
}

/// Checks that get_heat_radiation uses the hotter of the fire and the terrain on one tile.
/// Fire 3 on ground gives a direct heat of 3. Fire 1 on lava (heat 3) also gives 3, and the
/// total heat equals the total from the same lava tile without fire.
TEST_CASE("heat_radiation_takes_hotter_of_fire_and_terrain", "[bodytemp]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    calendar::turn = calendar::turn_zero + 12_hours;
    auto& here = get_map();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    const auto source = pos + point(2, 0);
    const auto rebuild = [&here]() {
        here.invalidate_map_cache(0);
        here.build_map_cache(0);
    };
    g->place_player(pos);

    here.add_field(source, fd_fire, 3);
    rebuild();
    CHECK(get_heat_radiation(pos, true) == 3);
    here.remove_field(source, fd_fire);

    here.ter_set(source, ter_id("t_lava"));
    rebuild();
    const auto lava_only = get_heat_radiation(pos, false);
    REQUIRE(lava_only > 0);
    here.add_field(source, fd_fire, 1);
    REQUIRE(here.get_field_intensity(source, fd_fire) == 1);
    rebuild();
    CHECK(get_heat_radiation(pos, true) == 3);
    CHECK(get_heat_radiation(pos, false) == lava_only);
}

TEST_CASE("wetness_morale_interpolates_body_temperature", "[bodytemp][morale]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& dummy = get_avatar();
    dummy.drench_mut_calc();
    const auto clothed = GENERATE(false, true);
    if (clothed) { dummy.wear_item(item::spawn("test_longshirt")); }
    dummy.get_part(body_part_torso).set_wetness(40);
    struct wetness_case {
        units::temperature temperature;
        int naked_morale;
        int clothed_morale;
    };
    for (const auto& test : std::to_array<wetness_case>(
             {{.temperature = 33_c, .naked_morale = 5, .clothed_morale = -10},
              {.temperature = 34_c, .naked_morale = 5, .clothed_morale = -10},
              {.temperature = 35.5_c, .naked_morale = 5, .clothed_morale = -11},
              {.temperature = 37_c, .naked_morale = 6, .clothed_morale = -12},
              {.temperature = 40_c, .naked_morale = 7, .clothed_morale = -15},
              {.temperature = 41_c, .naked_morale = 7, .clothed_morale = -15}})) {
        CAPTURE(test.temperature, clothed);
        dummy.clear_morale();
        dummy.set_temp_cur(test.temperature);
        for (auto turn = 0; turn < 20; ++turn) { dummy.apply_wetness_morale(50_f); }
        CHECK(dummy.get_morale(MORALE_WET) == (clothed ? test.clothed_morale : test.naked_morale));
    }
}

struct body_part_temp {
    body_part_temp(bodypart_str_id part, int temperature): part(part), temperature(temperature) {}
    bodypart_str_id part;
    int temperature;

    auto operator==(const body_part_temp& other) const -> bool {
        return part == other.part && temperature == other.temperature;
    }
};

namespace std {

template <> struct hash<body_part_temp> {
    auto operator()(body_part_temp const& bpt) const noexcept -> std::size_t {
        auto tuple_hash = cata::auto_hash<std::tuple<const bodypart_str_id&, const int&>>();
        return tuple_hash(std::forward_as_tuple(bpt.part, bpt.temperature));
    }
};

} // namespace std

struct temperature_threshold {
    constexpr temperature_threshold(units::temperature v, const char* n)
        : value(units::to_legacy_bodypart_temp(v)),
          name(n) {}

    int value;
    const char* name;
};

#define t(x) temperature_threshold(x, #x)

constexpr std::array<temperature_threshold, 7> bodytemps = {
    {t(BODYTEMP_FREEZING), t(BODYTEMP_VERY_COLD), t(BODYTEMP_COLD), t(BODYTEMP_NORM),
     t(BODYTEMP_HOT), t(BODYTEMP_VERY_HOT), t(BODYTEMP_SCORCHING)}};

#undef t

auto operator<<(std::ostream& os, const body_part_temp& bpt) -> std::ostream&;
auto operator<<(std::ostream& os, const body_part_temp& bpt) -> std::ostream& {
    // Stringify the temperature to avoid Catch adding hex
    return os << std::to_string(bpt.temperature);
}

auto operator<<(std::ostream& os, const std::vector<body_part_temp>& bpts) -> std::ostream&;
auto operator<<(std::ostream& os, const std::vector<body_part_temp>& bpts) -> std::ostream& {
    os << "[";
    for (const auto& e : bpts) { os << e << ","; }
    return os << "]\n";
}

class temperatures_wrapper: public std::vector<int> {
    using base_type = std::vector<int>;

public:
    temperatures_wrapper(const base_type& base): base_type(base) {}
};

auto operator<<(std::ostream& os, const temperatures_wrapper& arr) -> std::ostream&;
auto operator<<(std::ostream& os, const temperatures_wrapper& arr) -> std::ostream& {
    os << "[\n";
    for (size_t i = 0; i < arr.size() / 2; i++) { os << string_format("%6d, ", arr[i]); }
    // Ugly split like that because otherwise it gets wrapped seemingly randomly
    os << "\n";
    for (size_t i = arr.size() / 2; i < arr.size() - 1; i++) {
        os << string_format("%6d, ", arr[i]);
    }
    os << string_format("%6d", arr[arr.size() - 1]);

    os << "\n]";
    return os;
}

static auto get_temp_cur(const Character& c, const bodypart_str_id& bp) -> int {
    auto iter = c.get_body().find(bp);
    if (iter == c.get_body().end()) {
        debugmsg("%s has no %s", c.disp_name().c_str(), bp.c_str());
        return 0;
    }

    return units::to_legacy_bodypart_temp(iter->second.get_temp_cur());
}

// Run update_bodytemp() until core body temperature settles.
static auto converge_temperature(
    player& p, size_t iters, int start_temperature = units::to_legacy_bodypart_temp(BODYTEMP_NORM))
    -> std::vector<int> {
    constexpr size_t n_history = 10;
    REQUIRE(get_weather().weather_id == WEATHER_CLOUDY);
    REQUIRE(get_weather().windspeed == units::from_kmh(0));

    for (auto& pr : p.get_body()) {
        pr.second.set_temp_cur(units::from_legacy_bodypart_temp(start_temperature));
        pr.second.set_temp_conv(units::from_legacy_bodypart_temp(start_temperature));
    }

    bool converged = false;

    std::unordered_set<std::vector<body_part_temp>, cata::range_hash> history(iters);
    std::list<std::vector<body_part_temp>> last_n_history;

    const auto& parts = p.get_body();

    for (size_t i = 0; i < iters; i++) {
        std::vector<body_part_temp> current_iter_temperature;
        current_iter_temperature.reserve(parts.size());
        for (const auto& pr : parts) {
            current_iter_temperature.emplace_back(pr.first, get_temp_cur(p, pr.first));
        }
        if (history.contains(current_iter_temperature)) {
            converged = true;
            break;
        }

        history.emplace(current_iter_temperature);
        last_n_history.emplace_front(current_iter_temperature);
        while (last_n_history.size() > n_history) { last_n_history.pop_back(); }
        p.update_bodytemp(get_map(), get_weather());
    }

    std::vector<int> result;
    std::transform(
        p.get_body().begin(), p.get_body().end(), std::back_insert_iterator(result),
        [](const auto& pr) { return units::to_legacy_bodypart_temp(pr.second.get_temp_cur()); });

    CAPTURE(iters);
    CAPTURE(result);
    CAPTURE(last_n_history);
    // If it doesn't converge, it's usually very close to it anyway, so don't fail
    CHECK(converged);
    return result;
}

static void equip_clothing(player& p, const std::vector<std::string>& clothing) {
    for (const std::string& c : clothing) {
        p.wear_item(item::spawn(itype_id(c), calendar::start_of_cataclysm));
    }
}

// TODO: Find good name
/**
 * Table of temperature ranges closest to given body temperature.
 * That is, [0] to [1] is the range where FREEZING is the closest.
 */
static auto bodytemp_voronoi() -> std::array<int, 8> {
    std::array<int, 8> midpoints;
    midpoints[0] = INT_MIN;
    midpoints[7] = INT_MAX;
    for (int i = 0; i < 6; i++) {
        midpoints[i + 1] = (bodytemps[i].value + bodytemps[i + 1].value) / 2;
    }

    return midpoints;
}

// Run the tests for each of the temperature setpoints.
static void test_temperature_spread(
    player& p, const std::array<units::temperature, 7>& air_temperatures) {
    const auto thresholds = bodytemp_voronoi();
    for (int i = 0; i < 7; i++) {
        get_weather().temperature = air_temperatures[i];
        get_weather().clear_temp_cache();
        CAPTURE(air_temperatures[i]);
        CAPTURE(get_weather().temperature);
        int converged_temperature = converge_temperature(p, 1500, bodytemps[i].value)[0];
        auto expected_body_temperature = bodytemps[i].name;
        CAPTURE(expected_body_temperature);
        int air_temperature_celsius = to_celsius(air_temperatures[i]);
        CAPTURE(air_temperature_celsius);
        int min_temperature = thresholds[i];
        int max_temperature = thresholds[i + 1];
        CHECK(converged_temperature > min_temperature);
        CHECK(converged_temperature < max_temperature);
    }
}

const std::vector<std::string> light_clothing = {
    {"hat_ball", "bandana", "tshirt", "gloves_fingerless", "jeans", "socks", "sneakers"}};

const std::vector<std::string> heavy_clothing = {
    {"hat_knit", "tshirt", "vest", "trenchcoat", "gloves_wool", "long_underpants", "pants_army",
     "socks_wool", "boots"}};

const std::vector<std::string> arctic_clothing = {{
    "balclava",
    "goggles_ski",
    "hat_hunting",
    "under_armor",
    "vest",
    "coat_winter",
    "gloves_liner",
    "gloves_winter",
    "long_underpants",
    "pants_fur",
    "socks_wool",
    "boots_winter",
}};

static void guarantee_neutral_weather(const player& p, weather_manager& weather) {
    weather.weather_id = WEATHER_CLOUDY;
    weather.weather_override = WEATHER_CLOUDY;
    weather.windspeed = units::from_kmh(0);
    weather.override_humidity(0);
    REQUIRE(!get_map().has_flag(TFLAG_SWIMMABLE, p.bub_pos()));
    REQUIRE(!get_map().has_flag(TFLAG_DEEP_WATER, p.bub_pos()));
    REQUIRE(!g->is_in_sunlight(p.bub_pos()));
    REQUIRE(!get_map().veh_at(p.bub_pos()));

    const w_point& wp = weather.get_precise();
    const oter_id& cur_om_ter = ACTIVE_OVERMAP_BUFFER.ter(p.abs_omt_pos());
    bool sheltered = g->is_sheltered(p.bub_pos());
    const auto total_windpower = get_local_windpower({
        .windpower = weather.windspeed,
        .omter = cur_om_ter,
        .location = p.abs_pos(),
        .winddirection = weather.winddirection,
        .sheltered = sheltered,
    });
    int air_humidity = get_local_humidity(wp.humidity, weather.weather_id, sheltered);

    REQUIRE(air_humidity == 0);
    REQUIRE(total_windpower == units::from_kmh(0));
    REQUIRE(!const_cast<player&>(p).in_climate_control());
    REQUIRE(!p.can_use_floor_warmth());
    REQUIRE(get_heat_radiation(p.bub_pos(), true) == 0);

    for (const std::pair<const bodypart_str_id, bodypart>& elem : p.get_body()) {
        REQUIRE(elem.second.get_wetness() == 0);
    }
}

TEST_CASE("Player body temperatures within expected bounds.", "[bodytemp][slow]") {
    clear_all_state();
    player& dummy = get_avatar();
    guarantee_neutral_weather(dummy, get_weather());

    SECTION("Nude target temperatures.") {
        test_temperature_spread(
            dummy,
            {{
                -19_c,
                -4_c,
                11_c,
                26_c,
                41_c,
                56_c,
                71_c,
            }});
    }

    SECTION("Lightly clothed target temperatures") {
        equip_clothing(dummy, light_clothing);
        test_temperature_spread(
            dummy,
            {{
                -22_c,
                -7_c,
                8_c,
                24_c,
                39_c,
                54_c,
                69_c,
            }});
    }

    SECTION("Heavily clothed target temperatures") {
        equip_clothing(dummy, heavy_clothing);
        test_temperature_spread(
            dummy,
            {{
                -39_c,
                -23_c,
                -4_c,
                15_c,
                33_c,
                48_c,
                63_c,
            }});
    }

    SECTION("Arctic gear target temperatures") {
        equip_clothing(dummy, arctic_clothing);
        test_temperature_spread(
            dummy,
            {{
                -76_c,
                -61_c,
                -43_c,
                -17_c,
                9_c,
                35_c,
                50_c,
            }});
    }
}

/**
 * Finds air temperatures for which body temperature is closest to exact "named" value.
 * FREEZING, HOT, etc.
 */
static auto find_temperature_points(player& p) -> std::array<units::temperature, bodytemps.size()> {
    constexpr int min_air_temp = -200;
    constexpr int max_air_temp = 200;
    std::array<std::pair<int, int>, bodytemps.size()> value_distances;
    std::fill(value_distances.begin(), value_distances.end(), std::make_pair(0, INT_MAX));
    std::vector<temperatures_wrapper> all_converged_temperatures;
    all_converged_temperatures.resize(max_air_temp - min_air_temp, temperatures_wrapper({}));
    for (int i = min_air_temp; i < max_air_temp; i++) {
        get_weather().temperature = units::from_millidegree_celsius(i * 500);
        get_weather().clear_temp_cache();
        all_converged_temperatures[i - min_air_temp] = converge_temperature(p, 10000);
        int converged_torso_temp = all_converged_temperatures[i - min_air_temp][0];
        // 0 - FREEZING, 6 - SCORCHING
        for (size_t temperature_index = 0; temperature_index < bodytemps.size();
             temperature_index++) {
            int distance_to_definition = std::abs(
                bodytemps[temperature_index].value - converged_torso_temp);
            if (distance_to_definition < value_distances[temperature_index].second) {
                value_distances[temperature_index] = std::make_pair(i, distance_to_definition);
            }
        }
    }

    // Check if higher starting temperature means higher end temperature (it obviously should, but
    // doesn't?)
    for (int air_temperature = min_air_temp + 1; air_temperature < max_air_temp;
         air_temperature++) {
        CAPTURE(air_temperature);
        CAPTURE(units::from_fahrenheit(air_temperature));
        size_t index = air_temperature - min_air_temp;
        CAPTURE(all_converged_temperatures[index]);
        CAPTURE(all_converged_temperatures[index - 1]);
        CHECK(all_converged_temperatures[index][0] >= all_converged_temperatures[index - 1][0]);
    }

    std::array<units::temperature, 7> points;
    std::transform(
        value_distances.begin(), value_distances.end(), points.begin(),
        [](const std::pair<int, int>& pr) {
            // Round it to nearest full Celsius, for nicer display
            return units::from_celsius(std::round(units::fahrenheit_to_celsius(pr.first)));
        });

    auto sorted_copy = points;
    std::sort(sorted_copy.begin(), sorted_copy.end());
    CHECK(sorted_copy == points);
    return points;
}

static void print_temperatures(
    const std::array<units::temperature, bodytemps.size()>& temperatures) {
    std::string s = "{{";
    for (auto& t : temperatures) { s += std::to_string(units::to_celsius(t)) + "_c,"; }
    s += "}}\n";
    cata_printf(s);
}

TEST_CASE("Find air temperatures for given body temperatures.", "[.][bodytemp]") {
    clear_all_state();
    player& dummy = get_avatar();
    guarantee_neutral_weather(dummy, get_weather());

    SECTION("Nude target temperatures.") {
        const auto points = find_temperature_points(dummy);
        print_temperatures(points);
    }

    SECTION("Lightly clothed target temperatures") {
        equip_clothing(dummy, light_clothing);
        const auto points = find_temperature_points(dummy);
        print_temperatures(points);
    }

    SECTION("Heavily clothed target temperatures") {
        equip_clothing(dummy, heavy_clothing);
        const auto points = find_temperature_points(dummy);
        print_temperatures(points);
    }

    SECTION("Arctic gear target temperatures") {
        equip_clothing(dummy, arctic_clothing);
        const auto points = find_temperature_points(dummy);
        print_temperatures(points);
    }
}

// Ugly pasta, for simplicity
static auto find_converging_water_temp(
    player& p, int expected_water, units::temperature expected_bodytemp) -> int {
    constexpr int tol = 100;
    const auto legacy_expected_bodytemp = units::to_legacy_bodypart_temp(expected_bodytemp);
    REQUIRE(get_map().has_flag(TFLAG_SWIMMABLE, p.bub_pos()));
    REQUIRE(get_map().has_flag(TFLAG_DEEP_WATER, p.bub_pos()));
    int actual_water = expected_water;
    int step = 2 * 128;
    do {
        step /= 2;
        get_weather().water_temperature = units::from_fahrenheit(actual_water);
        get_weather().clear_temp_cache();
        const auto actual_temperature = static_cast<int>(
            std::lround(units::to_fahrenheit(get_weather().get_water_temperature(p.abs_pos()))));
        REQUIRE(std::abs(actual_temperature - actual_water) <= 1);

        int converged_temperature = converge_temperature(p, 10000)[0];
        const auto high_enough = legacy_expected_bodytemp - tol <= converged_temperature;
        const auto low_enough = legacy_expected_bodytemp + tol >= converged_temperature;
        if (high_enough && low_enough) { return actual_water; }

        int direction = high_enough ? -1 : 1;
        actual_water += direction * step;
    } while (step > 0);
    bool converged = step > 0;
    CHECK(converged);

    return actual_water;
}

// Also ugly pasta, also for simplicity
static void test_water_temperature_spread(player& p, const std::array<int, 7>& expected_temps) {
    std::array<int, 7> actual_temps;
    actual_temps[0] = find_converging_water_temp(p, expected_temps[0], BODYTEMP_FREEZING);
    actual_temps[1] = find_converging_water_temp(p, expected_temps[1], BODYTEMP_VERY_COLD);
    actual_temps[2] = find_converging_water_temp(p, expected_temps[2], BODYTEMP_COLD);
    actual_temps[3] = find_converging_water_temp(p, expected_temps[3], BODYTEMP_NORM);
    actual_temps[4] = find_converging_water_temp(p, expected_temps[4], BODYTEMP_HOT);
    actual_temps[5] = find_converging_water_temp(p, expected_temps[5], BODYTEMP_VERY_HOT);
    actual_temps[6] = find_converging_water_temp(p, expected_temps[6], BODYTEMP_SCORCHING);
    CHECK(actual_temps == expected_temps);
}

TEST_CASE("Player body temperatures in water.", "[.][bodytemp]") {
    clear_all_state();
    player& dummy = get_avatar();

    const tripoint_bub_ms& pos = dummy.bub_pos();

    get_map().ter_set(pos, t_water_dp);
    REQUIRE(get_map().has_flag(TFLAG_SWIMMABLE, pos));
    REQUIRE(get_map().has_flag(TFLAG_DEEP_WATER, pos));
    REQUIRE(!g->is_in_sunlight(pos));
    get_weather().weather_id = WEATHER_CLOUDY;

    dummy.drench(
        100,
        {bodypart_str_id("leg_l"), bodypart_str_id("leg_r"), bodypart_str_id("torso"),
         bodypart_str_id("arm_l"), bodypart_str_id("arm_r"), bodypart_str_id("head"),
         bodypart_str_id("eyes"), bodypart_str_id("mouth"), bodypart_str_id("foot_l"),
         bodypart_str_id("foot_r"), bodypart_str_id("hand_l"), bodypart_str_id("hand_r")},
        true);

    SECTION("Nude target temperatures.") {
        test_water_temperature_spread(dummy, {{38, 53, 70, 86, 102, 118, 135}});
    }

    // Not supposed to be very protective under water
    SECTION("Arctic gear target temperatures") {
        equip_clothing(dummy, arctic_clothing);
        test_water_temperature_spread(dummy, {{25, 42, 57, 76, 112, 128, 144}});
    }

    // Should keep warmth under water
    SECTION("Swimming gear target temperatures") {
        equip_clothing(dummy, {"wetsuit_hood", "wetsuit"});
        test_water_temperature_spread(dummy, {{31, 48, 63, 82, 108, 124, 140}});
    }
}

static void hypothermia_check(
    player& p, int water_temperature, time_duration expected_time,
    units::temperature expected_temperature) {
    const auto legacy_expected_temperature = units::to_legacy_bodypart_temp(expected_temperature);
    get_weather().water_temperature = units::from_fahrenheit(water_temperature);
    get_weather().clear_temp_cache();
    int expected_turns = to_turns<int>(expected_time);
    int lower_bound = expected_turns * 0.8f;
    int upper_bound = expected_turns * 1.2f;

    int actual_time;
    for (actual_time = 0; actual_time < upper_bound * 2; actual_time++) {
        p.update_bodytemp(get_map(), get_weather());
        if (get_temp_cur(p, body_part_head) <= legacy_expected_temperature) { break; }
    }

    CHECK(actual_time >= lower_bound);
    CHECK(actual_time <= upper_bound);
    CHECK(get_temp_cur(p, body_part_head) <= legacy_expected_temperature);
}

TEST_CASE("Water hypothermia check.", "[.][bodytemp]") {
    clear_all_state();
    player& dummy = get_avatar();

    const tripoint_bub_ms& pos = dummy.bub_pos();

    get_map().ter_set(pos, t_water_dp);
    REQUIRE(get_map().has_flag(TFLAG_SWIMMABLE, pos));
    REQUIRE(get_map().has_flag(TFLAG_DEEP_WATER, pos));
    REQUIRE(!g->is_in_sunlight(pos));
    get_weather().weather_id = WEATHER_CLOUDY;

    dummy.drench(
        100,
        {bodypart_str_id("leg_l"), bodypart_str_id("leg_r"), bodypart_str_id("torso"),
         bodypart_str_id("arm_l"), bodypart_str_id("arm_r"), bodypart_str_id("head"),
         bodypart_str_id("eyes"), bodypart_str_id("mouth"), bodypart_str_id("foot_l"),
         bodypart_str_id("foot_r"), bodypart_str_id("hand_l"), bodypart_str_id("hand_r")},
        true);

    SECTION("Cold") {
        hypothermia_check(dummy, units::celsius_to_fahrenheit(20), 5_minutes, BODYTEMP_COLD);
    }

    SECTION("Very cold") {
        hypothermia_check(dummy, units::celsius_to_fahrenheit(10), 5_minutes, BODYTEMP_VERY_COLD);
    }

    SECTION("Freezing") {
        hypothermia_check(dummy, units::celsius_to_fahrenheit(0), 5_minutes, BODYTEMP_FREEZING);
    }
}

TEST_CASE("update_bodytemp keeps the body intact for a single step.", "[bodytemp]") {
    clear_all_state();
    player& dummy = get_avatar();
    guarantee_neutral_weather(dummy, get_weather());

    for (auto& pr : dummy.get_body()) {
        pr.second.set_temp_cur(BODYTEMP_NORM);
        pr.second.set_temp_conv(BODYTEMP_NORM);
    }

    const std::vector<bodypart_id> ids_before = dummy.get_all_body_parts(true);
    REQUIRE(!ids_before.empty());
    for (const bodypart_id& bp_id : ids_before) {
        INFO("before: " << bp_id.id().str());
        REQUIRE(bp_id.is_valid());
    }

    SECTION("Without clothing") {}

    SECTION("With worn clothing") { equip_clothing(dummy, heavy_clothing); }

    dummy.update_bodytemp(get_map(), get_weather());

    const std::vector<bodypart_id> ids_after = dummy.get_all_body_parts(true);
    CHECK(ids_after == ids_before);

    for (const bodypart_id& bp_id : ids_after) {
        INFO("after: " << bp_id.id().str());
        REQUIRE(bp_id.is_valid());
        const bodypart& part = dummy.get_part(bp_id);
        CHECK(part.get_str_id() == bp_id.id());
        CHECK(part.get_temp_cur() >= BODYTEMP_FREEZING);
        CHECK(part.get_temp_cur() <= BODYTEMP_SCORCHING);
    }
}

// Light a fire 2 tiles away while skipping: torso temp_conv keeps the old value for 1 turn, then
// reads the fire after ACTIVITY_SKIP_STAT_UPDATE_TICKS (60 s here), after
// reset_skip_bodytemp_cache, or when skipping stops.
TEST_CASE("skip_bodytemp_reads_new_heat_after_stat_update_interval", "[bodytemp][activity]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    calendar::turn = calendar::turn_zero + 12_hours;
    auto& you = get_avatar();
    auto& here = get_map();
    guarantee_neutral_weather(you, get_weather());
    const auto skip_state = restore_on_out_of_scope<bool>(you.in_skip_state);
    const auto interval = restore_on_out_of_scope<time_duration>(activity_skip_stat_update_ticks);
    activity_skip_stat_update_ticks = 60_seconds;
    const auto torso_conv = [&]() { return you.get_part(body_part_torso).get_temp_conv(); };
    const auto step = [&](const time_duration& dt) {
        calendar::turn += dt;
        you.update_bodytemp(here, get_weather());
    };
    you.in_skip_state = true;
    step(1_turns);
    const auto before = torso_conv();
    here.add_field(you.bub_pos() + point(2, 0), fd_fire, 3);
    step(1_turns);
    CHECK(torso_conv() == before);

    SECTION("after the interval") { step(60_turns); }
    SECTION("after reset_skip_bodytemp_cache") {
        reset_skip_bodytemp_cache();
        step(1_turns);
    }
    SECTION("after skipping stops") {
        you.in_skip_state = false;
        step(1_turns);
    }
    CHECK(torso_conv() > before);
}

TEST_CASE("player_move_through_vehicle_holes") {

    clear_all_state();
    player& dummy = get_avatar();

    const auto pos = dummy.bub_pos();

    get_map().add_vehicle(vproto_id("apc"), pos + tripoint_rel_ms(2, -1, 0), -45_degrees, 0, 0);
    get_map().build_map_cache(pos.z());

    REQUIRE(get_avatar().bub_pos() == pos);

    avatar_action::move(get_avatar(), get_map(), point_rel_ms::north_west());

    CHECK(get_avatar().bub_pos() == pos);
}

TEST_CASE("clear_skills_resets_exercise_and_highest_level", "[skill]") {
    // Checks that clear_skills leaves no training progress from an earlier test.
    // Level 3 electronics with 232 exercise must become level 0, exercise 0 and highest level 0.
    clear_all_state();
    auto& dummy = get_avatar();
    auto& electronics = dummy.get_skill_level_object(skill_id("electronics"));
    electronics.level(3);
    electronics.train(232, true);
    REQUIRE(electronics.exercise(true) == 232);

    dummy.clear_skills();

    CHECK(electronics.level() == 0);
    CHECK(electronics.exercise(true) == 0);
    CHECK(electronics.highestLevel() == 0);
}

TEST_CASE("clear_character_learns_autolearn_recipes_without_skill_entries", "[skill]") {
    // A new avatar has no skill entries, like the start avatar of some test seeds. After
    // clear_character it must know test_soldering_iron_autolearn, which needs electronics 0.
    clear_all_state();
    auto dummy = avatar{};
    clear_character(dummy);
    CHECK(dummy.knows_recipe(&recipe_id("test_soldering_iron_autolearn").obj()));
}

TEST_CASE("clear_character_leaves_no_activity_state", "[activity]") {
    // Checks that clear_character removes all activity state from an earlier test.
    // A stopped activity with index 7 and one backlog entry must become a fresh activity with
    // index 0 and an empty backlog, so a continued read does not reuse index 7.
    clear_all_state();
    auto& dummy = get_avatar();
    dummy.assign_activity(std::make_unique<player_activity>(activity_id("ACT_WAIT"), 100, 7));
    dummy.activity->set_to_null();
    dummy.backlog.emplace_front(std::make_unique<player_activity>(activity_id("ACT_WAIT"), 100));

    clear_character(dummy);

    CHECK(dummy.activity->is_null());
    CHECK(dummy.activity->index == 0);
    CHECK(dummy.backlog.empty());
}
