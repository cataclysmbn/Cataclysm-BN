#pragma once

#include "utils/enum_traits.h"
#include "utils/type_id.h"

#include <array>
#include <map>
#include <string>
#include <vector>

class item;
class monster;
class JsonObject;
class JsonArray;
class JsonIn;

enum body_part : int;

enum damage_type : int {
    DT_NULL = 0,   // null damage, doesn't exist
    DT_TRUE,       // typeless damage, should always go through
    DT_BIOLOGICAL, // internal damage, like from smoke or poison
    DT_BASH,       // bash damage
    DT_CUT,        // cut damage
    DT_ACID,       // corrosive damage, e.g. acid
    DT_STAB,       // stabbing/piercing damage
    DT_HEAT,       // e.g. fire, plasma
    DT_COLD,       // e.g. heatdrain, cryogrenades
    DT_DARK,       // e.g. eldritch blast from D&D, death coil from Warcraft
    DT_LIGHT,      // e.g. holy magic that damages undead, Holy light from Warcraft
    DT_PSI,        // e.g. mental magic from Spellforce, Mind Spike from D&D
    DT_ELECTRIC,   // e.g. electrical discharge
    DT_BULLET,     // bullets and other fast moving projectiles
    NUM_DT
};

template <> struct enum_traits<damage_type> {
    static constexpr damage_type last = NUM_DT;
};

struct damage_unit {
    damage_type type;
    float amount;
    float res_pen;
    float res_mult;
    float damage_multiplier;

    damage_unit(
        damage_type dt, float amt, float arpen = 0.0f, float armor_mult = 1.0f,
        float dmg_mult = 1.0f)
        : type(dt),
          amount(amt),
          res_pen(arpen),
          res_mult(armor_mult),
          damage_multiplier(dmg_mult) {}

    auto operator==(const damage_unit& other) const -> bool;

    /** Return damage_type as a human-readable string */
    auto get_name() const -> const std::string;

    /** Return damage_type as a string, designed for use with enchantment values */
    auto get_internal_name() const -> const std::string;
};

// a single atomic unit of damage from an attack. Can include multiple types
// of damage at different armor mitigation/penetration values
struct damage_instance {
    std::vector<damage_unit> damage_units;
    damage_instance();
    static auto physical(float bash, float cut, float stab, float arpen = 0.0f) -> damage_instance;
    damage_instance(
        damage_type dt, float amt, float arpen = 0.0f, float arpen_mult = 1.0f,
        float dmg_mult = 1.0f);
    void mult_damage(double multiplier, bool pre_armor = false);
    auto type_damage(damage_type dt) const -> float;
    auto total_damage() const -> float;
    void clear();
    auto empty() const -> bool;

    auto begin() -> std::vector<damage_unit>::iterator;
    auto begin() const -> std::vector<damage_unit>::const_iterator;
    auto end() -> std::vector<damage_unit>::iterator;
    auto end() const -> std::vector<damage_unit>::const_iterator;

    auto operator==(const damage_instance& other) const -> bool;

    /**
     * Adds damage to the instance.
     * If the damage type already exists in the instance, the old and new instance are normalized.
     * The normalization means that the effective damage can actually decrease (depending on
     * target's armor).
     */
    /*@{*/
    void add_damage(
        damage_type dt, float amt, float arpen = 0.0f, float arpen_mult = 1.0f,
        float dmg_mult = 1.0f);
    void add(const damage_instance& added_di);
    void add(const damage_unit& new_du);
    /*@}*/

    /**
     * Return the armour penetration value for a particular damage type
     * If the damage_instance has no such damage, return default value of 0
     */
    auto get_armor_pen(damage_type dt) const -> float;
    /**
     * Return the armour multiplier value for a particular damage type
     * If the damage_instance has no such damage, return default value of 1
     */
    auto get_armor_mult(damage_type dt) const -> float;
    /**
     * @return true if at least one damage_unit in this damage_instance has armour penetration or
     * multiplier different from the default
     */
    auto has_armor_piercing() const -> bool;

    void deserialize(JsonIn&);
};

struct dealt_damage_instance {
    std::array<int, NUM_DT> dealt_dams;
    bodypart_str_id bp_hit;

    dealt_damage_instance();
    void set_damage(damage_type dt, int amount);
    auto type_damage(damage_type dt) const -> int;
    auto total_damage() const -> int;
};

struct resistances {
    std::map<damage_type, float> flat;

    resistances();

    // If to_self is true, we want armor's own resistance, not one it provides to wearer
    resistances(const item& armor, bool to_self = false);
    void set_resist(damage_type dt, float amount);
    auto type_resist(damage_type dt) const -> float;

    auto get_effective_resist(const damage_unit& du) const -> float;

    auto combined_with(const resistances& other) const -> resistances;
};

auto get_dt_map() -> const std::map<std::string, damage_type>&;
auto dt_by_name(const std::string& name) -> damage_type;
auto name_by_dt(const damage_type& dt) -> std::string;

auto skill_by_dt(damage_type dt) -> const skill_id&;

auto load_damage_instance(const JsonObject& jo) -> damage_instance;
auto load_damage_instance(const JsonArray& jarr) -> damage_instance;

auto load_damage_instance_inherit(const JsonObject& jo, const damage_instance& parent)
    -> damage_instance;
auto load_damage_instance_inherit(const JsonArray& jarr, const damage_instance& parent)
    -> damage_instance;

auto load_resistances_instance(const JsonObject& jo) -> resistances;

// Returns damage or resistance data
// Handles some shorthands
auto load_damage_map(const JsonObject& jo) -> std::map<damage_type, float>;
