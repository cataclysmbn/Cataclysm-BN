#include "wind_noise.h"

#include <algorithm>
#include <cmath>

auto wind_noise_db(const units::speed wind) -> int {
    return static_cast<int>(std::min(150L, std::lround(2.24 * units::to_meters_per_second(wind))));
}
