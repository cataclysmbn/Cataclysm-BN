#pragma once

#include "generic_factory_implement.h"
#include "json.h"
#include "string_id.h"
#include "translations.h"
#include "type_id.h"

/**
 *  Flags used specifically for enchantments
 */
class enchantment_flag {
public:
    enchantment_flag() = default;

    IMPLEMENT_GENERIC_FACTORY_HEADER(enchantment_flag, load_enchantment_flags)

    auto get_parents() const -> std::set<enchantment_flag_id>;

    enchantment_flag_id id;

    translation info;

    bool was_loaded = false;

    std::set<enchantment_flag_id> conflicts = std::set<enchantment_flag_id>();

    std::set<enchantment_flag_id> parents = std::set<enchantment_flag_id>();

    // Needed for bindings
    auto operator==(const enchantment_flag& rhs) const -> bool { return id == rhs.id; }
    auto operator<(const enchantment_flag& rhs) const -> bool { return id < rhs.id; }
};
