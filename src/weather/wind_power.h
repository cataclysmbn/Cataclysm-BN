#pragma once

#include "math/coordinates.h"
#include "units/speed.h"

class mapbuffer;
struct local_wind_options;

struct wind_turbine_options {
    /// Power in W for each m/s of local wind.
    int rated_w = 0;
    /// Wind at the turbine, e.g. from get_local_windpower() or turbine_wind_at().
    units::speed local_wind;
    /// Wind in the open, `weather_manager::windspeed`.
    units::speed global_wind;
};

/// Power (W) of a wind turbine: `rated_w` times the local wind in m/s, rounded.
/// Local wind at or below a tenth of `global_wind` makes no power, e.g. a turbine on z-level 0
/// with a `BLOCK_WIND` tile upwind.
/// Vehicle wind turbines and wind turbine furniture both use this, so they make the same power.
/// E.g. rated_w 67 at 10 m/s local wind and 10 m/s global wind gives 670 W.
auto wind_turbine_power_w(const wind_turbine_options& opts) -> int;

/// Tile next to @p location on the side the wind comes from (@p winddirection in degrees).
/// When this tile has `BLOCK_WIND`, the wind at @p location drops to a tenth.
auto wind_blocker_pos(const tripoint_abs_ms& location, int winddirection) -> tripoint_abs_ms;

/// Wind speed at `opts.location` for the global wind `opts.windpower`, without a wall next to it.
/// Forest in `opts.omter` halves it, and each z-level above ground adds up to 8 km/h.
/// Ignores `winddirection` and `sheltered`. Use a tenth of the result when wind_blocker_pos() has
/// `BLOCK_WIND`. E.g. 20 km/h in a forest on z-level 1 gives 10 + 8 = 18 km/h.
auto open_windpower(const local_wind_options& opts) -> units::speed;

/// Wind speed that reaches a turbine at @p pos in the dimension of @p mb.
/// Walls come from @p mb, which can hold a dimension the player is not in.
/// Return 0 for an underground turbine.
auto turbine_wind_at(mapbuffer& mb, const tripoint_abs_ms& pos) -> units::speed;
