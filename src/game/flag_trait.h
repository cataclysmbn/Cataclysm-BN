#pragma once

#include "catalua_type_operators.h"
#include "type_id.h"

#include <set>
#include <string>
#include <vector>

class JsonObject;

class json_trait_flag {
    friend class DynamicDataLoader;
    friend class generic_factory<json_trait_flag>;

public:
    // used by generic_factory
    trait_flag_str_id id = trait_flag_str_id::NULL_ID();
    bool was_loaded = false;

    json_trait_flag() = default;

    /** Fetches flag definition (or null flag if not found) */
    static auto get(const std::string& id) -> const json_trait_flag&;

    /** Is this a valid (non-null) flag */
    operator bool() const;

    void check() const;

    /** true, if flags were loaded */
    static auto is_ready() -> bool;

    static auto get_all() -> const std::vector<json_trait_flag>&;

    LUA_TYPE_OPS(json_trait_flag, id);

private:
    std::set<trait_flag_str_id> conflicts_;

    /** Load flag definition from JSON (NO-OP) */
    void load(const JsonObject& jo, const std::string& src);

    /** Load all flags from JSON */
    static void load_all(const JsonObject& jo, const std::string& src);

    /** finalize */
    static void finalize_all();

    /** Check consistency of all loaded flags */
    static void check_consistency();

    /** Clear all loaded flags (invalidating any pointers) */
    static void reset();
};
