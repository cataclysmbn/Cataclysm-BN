#pragma once

#include "coordinates.h"
#include "type_id.h"

/// Power (W) of a wind turbine rated @p rated_w per unit of local wind speed.
/// Wind cut to a tenth of @p global_wind or less (blocked by an adjacent wall) makes no power.
/// Vehicle wind turbines and wind turbine furniture both use this, so they make the same power.
constexpr auto wind_turbine_power_w(int rated_w, double local_wind, int global_wind) -> int {
    if (local_wind <= global_wind / 10.0) { return 0; }
    return static_cast<int>(rated_w * local_wind);
}

/// Wind speed that reaches a turbine at @p pos in dimension @p dim,
/// after overmap terrain, height and adjacent walls change it. Underground turbines get no wind.
auto turbine_wind_at(const dimension_id& dim, const tripoint_abs_ms& pos) -> double;
