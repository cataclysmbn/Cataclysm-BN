#pragma once

#include "coordinates.h"
#include "type_id.h"
#include "units/speed.h"

class mapbuffer;

/// Power (W) of a wind turbine rated @p rated_w per unit of local wind speed.
/// Wind cut to a tenth of @p global_wind or less (blocked by an adjacent wall) makes no power.
/// Vehicle wind turbines and wind turbine furniture both use this, so they make the same power.
auto wind_turbine_power_w(int rated_w, units::speed local_wind, units::speed global_wind) -> int;

/// Tile next to @p location on the side the wind comes from (@p winddirection in degrees).
/// When this tile has `BLOCK_WIND`, the wind at @p location drops to a tenth.
auto wind_blocker_pos(const tripoint_abs_ms& location, int winddirection) -> tripoint_abs_ms;

/// Wind speed at @p location for the global wind speed @p windpower, without a wall next to it.
/// Forest in @p omter halves it, and each z-level above ground adds up to 5.
/// Use a tenth of the result (rounded down) when wind_blocker_pos() has `BLOCK_WIND`.
auto open_windpower(units::speed windpower, const oter_id& omter, const tripoint_abs_ms& location)
    -> units::speed;

/// Wind speed that reaches a turbine at @p pos in the dimension of @p mb.
/// Walls come from @p mb, which can hold a dimension the player is not in.
/// Return 0 for an underground turbine.
auto turbine_wind_at(mapbuffer& mb, const tripoint_abs_ms& pos) -> units::speed;
