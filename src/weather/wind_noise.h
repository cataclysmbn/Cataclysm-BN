#pragma once

#include "units/speed.h"

/// Returns the ambient wind noise in dB: 2.24 dB for each m/s, at most 150 dB.
/// For example, a 10 m/s wind gives 22 dB.
auto wind_noise_db(units::speed wind) -> int;
