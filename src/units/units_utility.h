#pragma once

#include "units/units.h"

#include <type_traits>

/**
 * Type of object that a measurement is taken on.  Used, for example, to display wind speed in m/s
 * while displaying vehicle speed in km/h.
 */
enum units_type { VU_VEHICLE, VU_WIND };

/** Divide @p num by @p den, rounding up
 *
 * @p num must be non-negative, @p den must be positive, and @c num+den must not overflow.
 */
template <typename T, typename U>
auto divide_round_up(units::quantity<T, U> num, units::quantity<T, U> den) -> T {
    T n = num.value();
    T d = den.value();
    return (n + d - 1) / d;
}

/** Given an angle, add or subtract multiples of 360_degrees until it's in the
 * range [0, 360_degrees).
 *
 * With a second argument, can use a different maximum.
 */
auto normalize(units::angle, units::angle mod = 360_degrees) -> units::angle;

template <typename T, typename U>
auto round_to_multiple_of(units::quantity<T, U> val, units::quantity<T, U> of)
    -> units::quantity<T, U>
    requires std::is_floating_point_v<T>
{
    int multiple = std::lround(val / of);
    return multiple * of;
}

/**
 * Create a units label for a velocity value.
 *
 * Gives the name of the velocity unit in the user selected unit system, either
 * "km/h", "ms/s" or "mph".  Used to add abbreviated unit labels to the output of
 * @ref convert_velocity.
 *
 * @param vel_units type of velocity desired (i.e. wind or vehicle)
 *
 * @return name of unit.
 */
auto velocity_units(units_type vel_units) -> const char*;

/**
 * Create a units label for a weight value.
 *
 * Gives the name of the weight unit in the user selected unit system, either
 * "kgs" or "lbs".  Used to add unit labels to the output of @ref convert_weight.
 *
 * @return name of unit
 */
auto weight_units() -> const char*;

/**
 * Create an abbreviated units label for a volume value.
 *
 * Returns the abbreviated name for the volume unit for the user selected unit system,
 * i.e. "c", "L", or "qt". Used to add unit labels to the output of @ref convert_volume.
 *
 * @return name of unit.
 */
auto volume_units_abbr() -> const char*;

/**
 * Create a units label for a volume value.
 *
 * Returns the abbreviated name for the volume unit for the user selected unit system,
 * ie "cup", "liter", or "quart". Used to add unit labels to the output of @ref convert_volume.
 *
 * @return name of unit.
 */
auto volume_units_long() -> const char*;

/**
 * Convert internal velocity units to units defined by user.
 *
 * @param velocity A velocity value in internal units: cm/s for @ref VU_VEHICLE and 0.01 km/h
 *                 for @ref VU_WIND.
 * @param vel_units General type of item this velocity is for (e.g. vehicles or wind)
 *
 * @returns Velocity in the user selected measurement system and in appropriate
 *          units for the object being measured. Wind shows m/s for the "km/h" option,
 *          e.g. 3600 (36 km/h) gives 10.
 */
auto convert_velocity(int velocity, units_type vel_units) -> double;

/**
 * Convert weight in grams to units defined by user (kg or lbs)
 *
 * @param weight to be converted.
 *
 * @returns Weight converted to user selected unit
 */
auto convert_weight(const units::mass& weight) -> double;

/**
 * Convert volume from ml to units defined by user.
 */
auto convert_volume(int volume) -> double;

/**
 * Convert volume from ml to units defined by user,
 * optionally returning the units preferred scale.
 */
auto convert_volume(int volume, int* out_scale) -> double;
