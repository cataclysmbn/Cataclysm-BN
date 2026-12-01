#include "wind_power.h"

#include "../overmap/overmapbuffer.h"
#include "weather.h"

auto wind_turbine_power_w(int rated_w, double local_wind, int global_wind) -> int {
    if (local_wind <= global_wind / 10.0) { return 0; }
    return static_cast<int>(rated_w * local_wind);
}

auto turbine_wind_at(const dimension_id& dim, const tripoint_abs_ms& pos) -> double {
    if (pos.z() < 0) { return 0.0; }
    const auto& weather = get_weather();
    const auto& omt = get_overmapbuffer(dim).ter(project_to<coords::omt>(pos));
    return get_local_windpower(weather.windspeed, omt, pos, weather.winddirection, false);
}
