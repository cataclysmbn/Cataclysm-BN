#include "wind_power.h"

#include "../overmap/overmapbuffer.h"
#include "weather.h"

auto turbine_wind_at(const dimension_id& dim, const tripoint_abs_ms& pos) -> double {
    if (pos.z() < 0) { return 0.0; }
    const auto& weather = get_weather();
    const auto& omt = get_overmapbuffer(dim).ter(project_to<coords::omt>(pos));
    return get_local_windpower(weather.windspeed, omt, pos, weather.winddirection, false);
}
