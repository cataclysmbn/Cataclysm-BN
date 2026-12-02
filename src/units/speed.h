#pragma once

#include "units_def.h"

#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace units {

class speed_in_meters_per_second_tag {};

using speed = quantity<double, speed_in_meters_per_second_tag>;

auto from_meters_per_second(double v) -> speed;

auto from_kmh(double v) -> speed;

auto to_kmh(const speed& v) -> double;

/// Legacy conversion factor for old unitless wind speeds in JSON, which are in mph.
constexpr auto legacy_speed_factor = speed(0.44704, speed_in_meters_per_second_tag{});

/// Round to whole mph.
auto to_mph(const speed& v) -> int;

auto operator<<(std::ostream& o, speed_in_meters_per_second_tag) -> std::ostream&;

/// Unit names that JSON strings can use, e.g. "16 km/h".
extern const std::vector<std::pair<std::string, speed>> speed_units;

} // namespace units
