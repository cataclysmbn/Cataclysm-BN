#include "units/speed.h"

#include <cmath>

namespace units {

auto from_meters_per_second(const double v) -> speed {
    return speed(v, speed_in_meters_per_second_tag{});
}

auto from_kmh(const double v) -> speed { return from_meters_per_second(v / 3.6); }

auto to_kmh(const speed& v) -> double { return v.value() * 3.6; }

auto to_mph(const speed& v) -> int {
    return static_cast<int>(std::lround(v / legacy_speed_factor));
}

auto operator<<(std::ostream& o, speed_in_meters_per_second_tag) -> std::ostream& {
    return o << "m/s";
}

const auto speed_units = std::vector<std::pair<std::string, speed>>{
    {"m/s", from_meters_per_second(1.0)},
    {"km/h", from_meters_per_second(1.0 / 3.6)},
};

} // namespace units
