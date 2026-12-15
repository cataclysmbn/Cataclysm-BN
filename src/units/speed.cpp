#include "units/speed.h"

namespace units {

auto from_meters_per_second(const double v) -> speed {
    return speed(v, speed_in_meters_per_second_tag{});
}

auto to_meters_per_second(const speed& v) -> double { return v.value(); }

/// Multiply by 1 / 3.6 like the "km/h" entry of `speed_units`, so JSON and code give equal values.
auto from_kmh(const double v) -> speed { return from_meters_per_second(v * (1.0 / 3.6)); }

auto to_kmh(const speed& v) -> double { return v.value() * 3.6; }

auto operator<<(std::ostream& o, speed_in_meters_per_second_tag) -> std::ostream& {
    return o << "m/s";
}

const auto speed_units = std::vector<std::pair<std::string, speed>>{
    {"m/s", from_meters_per_second(1.0)},
    {"km/h", from_meters_per_second(1.0 / 3.6)},
};

} // namespace units
