#pragma once

#include "catalua/catalua_type_operators.h"
#include "game/calendar.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

class JsonObject;
template <typename T> struct enum_traits;

enum vitamin_type : int { VITAMIN, TOXIN, DRUG, COUNTER, num_vitamin_types };

template <> struct enum_traits<vitamin_type> {
    static constexpr auto last = vitamin_type::num_vitamin_types;
};

class vitamin {
public:
    vitamin(): rate_(1_hours) {}

    auto type() const -> const vitamin_type& { return type_; }

    auto is_null() const -> bool { return id == vitamin_id::NULL_ID(); }

    auto name() const -> std::string { return name_.translated(); }

    auto has_flag(const std::string& flag) const -> bool { return flags_.contains(flag); }

    /** Disease effect with increasing intensity proportional to vitamin deficiency */
    auto deficiency() const -> const efftype_id& { return deficiency_; }

    /** Disease effect with increasing intensity proportional to vitamin excess */
    auto excess() const -> const efftype_id& { return excess_; }

    /** Lower bound for deficiency of this vitamin */
    auto min() const -> int { return min_; }

    /** Upper bound for any accumulation of this vitamin */
    auto max() const -> int { return max_; }

    /**
     * Usage rate of vitamin (time to consume unit)
     * Lower bound is zero whereby vitamin is not required (but may still accumulate)
     */
    auto rate() const -> time_duration { return rate_; }

    /** Get intensity of deficiency or zero if not deficient for specified qty */
    auto severity(int qty) const -> int;

    /** Load vitamin from JSON definition */
    static void load_vitamin(const JsonObject& jo, const std::string& src);

    void load(const JsonObject& jo, const std::string& src);

    /** Get all currently loaded vitamins */
    static auto all() -> const std::vector<vitamin>&;

    /** Check consistency of all loaded vitamins */
    static void check_consistency();
    void check() const;

    /** Clear all loaded vitamins (invalidating any pointers) */
    static void reset();

    vitamin_id id = vitamin_id::NULL_ID();

    bool was_loaded;

private:
    vitamin_type type_ = vitamin_type::num_vitamin_types;
    translation name_;
    efftype_id deficiency_;
    efftype_id excess_;
    int min_ = 0;
    int max_ = 0;
    time_duration rate_ = 0_turns;
    std::vector<std::pair<int, int>> disease_;
    std::vector<std::pair<int, int>> disease_excess_;
    std::set<std::string> flags_;

public:
    LUA_TYPE_OPS(vitamin, id);
};
