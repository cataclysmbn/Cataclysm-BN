#pragma once

#include "units/units_def.h"

#include <algorithm>
#include <concepts>
#include <cstdint>

namespace units {

class volume_in_milliliter_tag {};

using volume = quantity<std::int64_t, volume_in_milliliter_tag>;

const volume volume_min = units::
    volume(std::numeric_limits<units::volume::value_type>::min(), units::volume::unit_type{});

const volume volume_max = units::
    volume(std::numeric_limits<units::volume::value_type>::max(), units::volume::unit_type{});

template <typename value_type>
constexpr auto from_milliliter(const value_type v)
    -> quantity<value_type, volume_in_milliliter_tag> {
    return quantity<value_type, volume_in_milliliter_tag>(v, volume_in_milliliter_tag{});
}

template <std::integral value_type> constexpr auto from_liter(const value_type v) -> volume {
    return from_milliliter(static_cast<volume::value_type>(v) * 1000);
}

template <std::floating_point value_type>
constexpr auto from_liter(const value_type v) -> quantity<value_type, volume_in_milliliter_tag> {
    return from_milliliter<value_type>(v * 1000);
}

template <typename value_type>
constexpr auto to_milliliter(const quantity<value_type, volume_in_milliliter_tag>& v)
    -> value_type {
    return v / from_milliliter<value_type>(1);
}

constexpr auto to_liter(const volume& v) -> double { return v.value() / 1000.0; }

// Legacy conversions factor for old volume values.
// Don't use in new code! Use one of the from_* functions instead.
static constexpr volume legacy_volume_factor = from_milliliter(250);

} // namespace units

// Implicitly converted to volume, which has int64_t as value_type!
constexpr auto operator""_ml(const unsigned long long v) -> units::volume {
    return units::from_milliliter(v);
}

constexpr auto operator""_ml(const long double v)
    -> units::quantity<double, units::volume_in_milliliter_tag> {
    return units::from_milliliter(v);
}

// Implicitly converted to volume, which has int64_t as value_type!
constexpr auto operator""_liter(const unsigned long long v) -> units::volume {
    return units::from_milliliter(v * 1000);
}

constexpr auto operator""_liter(const long double v)
    -> units::quantity<double, units::volume_in_milliliter_tag> {
    return units::from_milliliter(v * 1000);
}
