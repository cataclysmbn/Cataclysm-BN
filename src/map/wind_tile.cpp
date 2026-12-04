#include "wind_tile.h"

#include "../weather/weather.h"
#include "../weather/wind_power.h"
#include "map/distribution_grid.h"
#include "utils/json.h"

#include <algorithm>
#include <climits>
#include <cstdint>

namespace {

/// Energy is added in steps of this length to keep grid updates cheap.
constexpr auto tick_length = 5_minutes;

} // namespace

auto wind_tile::update_internal(time_point to, const tripoint_abs_ms& p, distribution_grid& grid)
    -> void {
    const auto ticks = calendar::ticks_between(get_last_updated(), to, tick_length);
    if (ticks == 0) { return; }

    // W * s = J; the grid stores kJ.
    const auto energy_kj =
        std::int64_t{get_power_w(p, grid.get_mapbuffer())} * to_seconds<std::int64_t>(tick_length)
        * ticks / 1000;
    if (energy_kj <= 0) { return; }
    grid.mod_resource(static_cast<int>(std::min<std::int64_t>(energy_kj, INT_MAX)));
}

auto wind_tile::get_power_w(const tripoint_abs_ms& p, mapbuffer& mb) const -> int {
    return wind_turbine_power_w({
        .rated_w = power,
        .local_wind = turbine_wind_at(mb, p),
        .global_wind = get_weather().windspeed,
    });
}

auto wind_tile::clone() const -> active_tile_data* { return new wind_tile(*this); }

auto wind_tile::get_type() const -> const std::string& {
    static const auto type = std::string{"wind"};
    return type;
}

auto wind_tile::store(JsonOut& jsout) const -> void { jsout.member("power", power); }

auto wind_tile::load(JsonObject& jo) -> void { jo.read("power", power); }
