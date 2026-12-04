#pragma once

#include "utils/type_id.h"

#include <optional>
#include <string>

class Character;

struct points_left {
    int stat_points = 0;
    int trait_points = 0;
    int skill_points = 0;

    enum point_limit : int {
        FREEFORM = 0,
        ONE_POOL,
        MULTI_POOL,
        TRANSFER,
    };
    point_limit limit = point_limit::FREEFORM;

    points_left();
    void init_from_options();
    // Highest amount of points to spend on stats without points going invalid
    auto stat_points_left() const -> int;
    auto trait_points_left() const -> int;
    auto skill_points_left() const -> int;
    auto is_freeform() -> bool;
    auto is_valid() -> bool;
    auto has_spare() -> bool;
    auto to_string() -> std::string;
};

namespace newcharacter {
/** Returns the id of a random starting trait that costs >= 0 points */
auto random_good_trait() -> trait_id;
/** Returns the id of a random starting trait that costs < 0 points */
auto random_bad_trait() -> trait_id;
/**
 * Adds mandatory scenario and profession traits unless character already has them.
 * And if they do, refunds the points.
 */
void add_traits(Character& ch);
void add_traits(Character& ch, points_left& points);
/**
 * Adds scenario and profession perks
 * Currently the only way to get perks in the basegame
 */
void add_perks(Character& ch);
/** Adds configured default mutation traits when their mutation type is missing. */
auto add_default_mutation_type_traits(Character& ch) -> void;

/** Returns true if character has a conflicting trait to the bionic. */
auto bionic_has_conflict(const Character& ch, const bionic_id& b) -> bool;
/** Returns true if character has a conflicting trait to the entered trait. */
auto has_conflicting_trait(const Character& ch, const trait_id& t) -> bool;
/** Returns true if charcater has a trait which upgrades into the entered trait. */
auto has_lower_trait(const Character& ch, const trait_id& t) -> bool;
/** Returns true if character has a trait which is an upgrade of the entered trait. */
auto has_higher_trait(const Character& ch, const trait_id& t) -> bool;
/** Returns true if character has a trait that shares a type with the entered trait. */
auto has_same_type_trait(const Character& ch, const trait_id& t) -> bool;
/**
 * Returns the trait that picking @p t replaces when they share a mutation type that swaps on
 * conflict (e.g. a new skin tone replaces the old one), or nothing if there is no such trait.
 */
auto find_swapped_trait(const Character& ch, const trait_id& t) -> std::optional<trait_id>;
/**
 * Removes trait @p t (which the character must have) during character creation and gives back
 * the trait points it cost.
 * Also updates the good / bad point totals that are capped by MAX_TRAIT_POINTS.
 */
auto remove_trait_and_refund(
    Character& ch, const trait_id& t, points_left& points, int& num_good, int& num_bad) -> void;
} // namespace newcharacter
