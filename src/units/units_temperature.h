#pragma once

#include "units/units_def.h"

#include <algorithm>

namespace units {

constexpr auto fahrenheit_to_celsius(double fahrenheit) -> double {
    return ((fahrenheit - 32.0) * 5.0 / 9.0);
}

/**
 * Convert a temperature from degrees Fahrenheit to Kelvin.
 *
 * @return Temperature in degrees K.
 */
constexpr auto fahrenheit_to_kelvin(double fahrenheit) -> double {
    return fahrenheit_to_celsius(fahrenheit) + 273.15;
}

/**
 * Convert a temperature from Kelvin to degrees Fahrenheit.
 *
 * @return Temperature in degrees C.
 */
constexpr auto kelvin_to_fahrenheit(double kelvin) -> double {
    return 1.8 * (kelvin - 273.15) + 32;
}

/**
 * Convert a temperature from Celsius to degrees Fahrenheit.
 *
 * @return Temperature in degrees F.
 */
constexpr auto celsius_to_fahrenheit(double celsius) -> double { return celsius * 9 / 5 + 32; }

/**
 * Convert a temperature from Celsius to kelvins.
 *
 * @return Temperature in degrees F.
 */
constexpr auto celsius_to_kelvin(double celsius) -> double { return celsius + 273.15; }

class temperature_in_millidegree_celsius_tag {};

using temperature = quantity<int, temperature_in_millidegree_celsius_tag>;

// Temperature contains different units and multiplication can get weird
// Say, 10 * 1_f != 10_f
template <> struct quantity_details<temperature_in_millidegree_celsius_tag> {
    using common_zero_point = std::false_type;
};

const temperature temperature_min = units::temperature(
    std::numeric_limits<units::temperature::value_type>::min(), units::temperature::unit_type{});

const temperature temperature_max = units::temperature(
    std::numeric_limits<units::temperature::value_type>::max(), units::temperature::unit_type{});

template <typename value_type>
constexpr auto from_millidegree_celsius(const value_type v)
    -> quantity<value_type, temperature_in_millidegree_celsius_tag> {
    return quantity<
        value_type,
        temperature_in_millidegree_celsius_tag>(v, temperature_in_millidegree_celsius_tag{});
}

template <typename value_type>
constexpr auto from_celsius(const value_type v)
    -> quantity<value_type, temperature_in_millidegree_celsius_tag> {
    const value_type max_temperature_celsius = std::numeric_limits<value_type>::max() / 1000;
    const value_type temperature = v > max_temperature_celsius ? max_temperature_celsius : v;
    return from_millidegree_celsius<value_type>(temperature * 1000);
}

template <typename value_type>
constexpr auto from_fahrenheit(const value_type v)
    -> quantity<value_type, temperature_in_millidegree_celsius_tag> {
    // Explicit casts to silence warnings about lossy conversions
    constexpr value_type max_temperature_fahrenheit = static_cast<value_type>(celsius_to_fahrenheit(
        // NOLINTNEXTLINE(bugprone-integer-division)
        static_cast<double>(std::numeric_limits<value_type>::max() / 1000)));
    const value_type temperature = v > max_temperature_fahrenheit ? max_temperature_fahrenheit : v;
    return from_millidegree_celsius<value_type>(
        static_cast<value_type>(fahrenheit_to_celsius(temperature) * 1000));
}

template <typename value_type>
constexpr auto to_millidegree_celsius(
    const quantity<value_type, temperature_in_millidegree_celsius_tag>& v) -> value_type {
    return v / from_millidegree_celsius<value_type>(1);
}

template <typename value_type>
constexpr auto to_celsius(const quantity<value_type, temperature_in_millidegree_celsius_tag>& v)
    -> value_type {
    return to_millidegree_celsius(v) / 1000.0;
}

template <typename value_type>
constexpr auto to_fahrenheit(const quantity<value_type, temperature_in_millidegree_celsius_tag>& v)
    -> value_type {
    return celsius_to_fahrenheit(to_millidegree_celsius(v) / 1000.0);
}

template <typename value_type>
constexpr auto to_kelvins(const quantity<value_type, temperature_in_millidegree_celsius_tag>& v)
    -> value_type {
    return celsius_to_kelvin(to_millidegree_celsius(v) / 1000.0);
}

} // namespace units

constexpr auto operator""_mc(const unsigned long long v) -> units::temperature {
    // Cast to int because fahrenheit conversion needs it
    // Rest gets it for consistency
    return units::from_millidegree_celsius<int>(v);
}

constexpr auto operator""_c(const unsigned long long v) -> units::temperature {
    return units::from_celsius<int>(v);
}

constexpr auto operator""_c(const long double v) -> units::temperature {
    return units::from_celsius<double>(static_cast<double>(v));
}

constexpr auto operator""_f(const unsigned long long v) -> units::temperature {
    return units::from_fahrenheit<int>(v);
}

#include "units/body_temperature.h"
