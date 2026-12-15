#include "wind_noise.h"

#include <algorithm>
#include <cmath>

namespace {

/// Add 2.24 dB of wind noise for each m/s (1 dB for each mph).
constexpr auto wind_noise_db_per_mps = 2.24;
constexpr auto max_wind_noise_db = 150L;

} // namespace

auto wind_noise_db(const units::speed wind) -> int {
    return static_cast<int>(std::min(
        max_wind_noise_db, std::lround(wind_noise_db_per_mps * units::to_meters_per_second(wind))));
}
