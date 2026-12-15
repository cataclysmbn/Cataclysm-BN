#include "wind_power.h"

#include "../map/mapbuffer.h"
#include "../map/mapdata.h"
#include "../map/submap.h"
#include "../overmap/overmap.h"
#include "../overmap/overmapbuffer.h"
#include "weather.h"

#include <algorithm>
#include <cmath>

namespace {

auto blocks_wind(mapbuffer& mb, const tripoint_abs_ms& p) -> bool {
    const auto split = project_remain<coords::sm>(p);
    const auto* sm = mb.lookup_submap_in_memory(split.quotient_tripoint);
    return sm
        && (sm->get_ter(split.remainder).obj().has_flag(TFLAG_BLOCK_WIND)
            || sm->get_furn(split.remainder).obj().has_flag(TFLAG_BLOCK_WIND));
}

} // namespace

auto wind_turbine_power_w(const wind_turbine_options& opts) -> int {
    if (opts.local_wind <= opts.global_wind / 10.0) { return 0; }
    return static_cast<int>(
        std::lround(opts.rated_w * units::to_meters_per_second(opts.local_wind)));
}

auto wind_blocker_pos(const tripoint_abs_ms& location, int winddirection) -> tripoint_abs_ms {
    const auto windvec = convert_wind_to_coord(winddirection);
    return location + point(windvec.x, windvec.y);
}

auto open_windpower(const local_wind_options& opts) -> units::speed {
    auto tmpwind = opts.windpower;
    // Over map terrain may modify the effect of wind.
    if (is_ot_match("forest", opts.omter, ot_match_type::type)
        || is_ot_match("forest_water", opts.omter, ot_match_type::type)) {
        tmpwind = tmpwind / 2;
    }
    if (opts.location.z() > 0) {
        tmpwind = tmpwind + (opts.location.z() * std::min(units::from_kmh(8), tmpwind));
    }
    return tmpwind;
}

auto turbine_wind_at(mapbuffer& mb, const tripoint_abs_ms& pos) -> units::speed {
    if (pos.z() < 0) { return {}; }
    const auto& weather = get_weather();
    const auto& omt = get_overmapbuffer(mb.get_dimension_id()).ter(project_to<coords::omt>(pos));
    const auto wind = open_windpower(
        {.windpower = weather.windspeed, .omter = omt, .location = pos});
    const auto blocked = blocks_wind(mb, wind_blocker_pos(pos, weather.winddirection));
    return blocked ? wind / 10 : wind;
}
