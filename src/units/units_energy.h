#pragma once

#include "units/units_def.h"

#include <algorithm>

namespace units {

class energy_in_joule_tag {};

using energy = quantity<int, energy_in_joule_tag>;

const energy energy_min = units::
    energy(std::numeric_limits<units::energy::value_type>::min(), units::energy::unit_type{});

const energy energy_max = units::
    energy(std::numeric_limits<units::energy::value_type>::max(), units::energy::unit_type{});

template <typename value_type>
constexpr auto from_joule(const value_type v) -> quantity<value_type, energy_in_joule_tag> {
    return quantity<value_type, energy_in_joule_tag>(v, energy_in_joule_tag{});
}

template <typename value_type>
constexpr auto from_kilojoule(const value_type v) -> quantity<value_type, energy_in_joule_tag> {
    const value_type max_energy_joules = std::numeric_limits<value_type>::max() / 1000;
    value_type energy = v * 1000 > max_energy_joules ? max_energy_joules : v * 1000;
    return from_joule<value_type>(energy);
}

template <typename value_type>
constexpr auto to_joule(const quantity<value_type, energy_in_joule_tag>& v) -> value_type {
    return v / from_joule<value_type>(1);
}

template <typename value_type>
constexpr auto to_kilojoule(const quantity<value_type, energy_in_joule_tag>& v) -> value_type {
    return to_joule(v) / 1000.0;
}

} // namespace units

constexpr auto operator""_J(const unsigned long long v) -> units::energy {
    return units::from_joule(v);
}

constexpr auto operator""_J(const long double v)
    -> units::quantity<double, units::energy_in_joule_tag> {
    return units::from_joule(v);
}

constexpr auto operator""_kJ(const unsigned long long v) -> units::energy {
    return units::from_kilojoule(v);
}

constexpr auto operator""_kJ(const long double v)
    -> units::quantity<double, units::energy_in_joule_tag> {
    return units::from_kilojoule(v);
}
