#pragma once

#include "units/units_def.h"

#include <algorithm>
#include <cstdint>

// yeah this is very cursed position for constant
// but if it's on game_constants.h it causes circular dependency
// TODO: move this to constants_mass or something
// 9.81m/(s^2) or newtons per kilogram
constexpr double GRAVITY_OF_EARTH = 9.81;

namespace units {

class mass_in_milligram_tag {};

using mass = quantity<std::int64_t, mass_in_milligram_tag>;

constexpr mass mass_min =
    units::mass(std::numeric_limits<units::mass::value_type>::min(), units::mass::unit_type{});

constexpr mass mass_max =
    units::mass(std::numeric_limits<units::mass::value_type>::max(), units::mass::unit_type{});


template <typename value_type>
constexpr auto from_milligram(const value_type v) -> quantity<value_type, mass_in_milligram_tag> {
    return quantity<value_type, mass_in_milligram_tag>(v, mass_in_milligram_tag{});
}

template <typename value_type>
constexpr auto from_gram(const value_type v) -> quantity<value_type, mass_in_milligram_tag> {
    return from_milligram(v * 1000);
}

template <typename value_type>
constexpr auto from_kilogram(const value_type v) -> quantity<value_type, mass_in_milligram_tag> {
    return from_gram(v * 1000);
}

template <typename value_type>
constexpr auto from_newton(const value_type v) -> quantity<value_type, mass_in_milligram_tag> {
    return from_kilogram(v / GRAVITY_OF_EARTH);
}

template <typename value_type>
constexpr auto to_milligram(const quantity<value_type, mass_in_milligram_tag>& v) -> value_type {
    return v.value();
}

template <typename value_type>
constexpr auto to_gram(const quantity<value_type, mass_in_milligram_tag>& v) -> value_type {
    return v.value() / 1000.0;
}

template <typename value_type>
constexpr auto to_kilogram(const quantity<value_type, mass_in_milligram_tag>& v) -> value_type {
    return v.value() / 1000000.0;
}

template <typename value_type>
constexpr auto to_newton(const quantity<value_type, mass_in_milligram_tag>& v) -> value_type {
    return to_kilogram(v) * GRAVITY_OF_EARTH;
}

} // namespace units

// Implicitly converted to mass, which has int as value_type!
constexpr auto operator""_milligram(const unsigned long long v) -> units::mass {
    return units::from_milligram(v);
}

constexpr auto operator""_gram(const unsigned long long v) -> units::mass {
    return units::from_gram(v);
}

constexpr auto operator""_kilogram(const unsigned long long v) -> units::mass {
    return units::from_kilogram(v);
}

constexpr auto operator""_newton(const unsigned long long v) -> units::mass {
    return units::from_newton(v);
}

constexpr auto operator""_milligram(const long double v)
    -> units::quantity<double, units::mass_in_milligram_tag> {
    return units::from_milligram(v);
}

constexpr auto operator""_gram(const long double v)
    -> units::quantity<double, units::mass_in_milligram_tag> {
    return units::from_gram(v);
}

constexpr auto operator""_kilogram(const long double v)
    -> units::quantity<double, units::mass_in_milligram_tag> {
    return units::from_kilogram(v);
}

constexpr auto operator""_newton(const long double v)
    -> units::quantity<double, units::mass_in_milligram_tag> {
    return units::from_newton(v);
}
