#pragma once

#include "calendar.h"
#include "character.h"
#include "item.h"
#include "json.h"
#include "type_id.h"
#include "utils/string_id.h"

using cond_params = std::map<std::string, std::string>;

class enchantment_condition_function {
public:
    enchantment_condition_function() = default;
    virtual ~enchantment_condition_function() = default;
    virtual auto check_item_condition(const item& /*it*/, const cond_params& /*params*/) const
        -> bool {
        return false;
    }
    virtual auto check_item_character_condition(
        const Character& /*you*/, const item& /*it*/, const cond_params& /*params*/) const -> bool {
        return false;
    }
    virtual auto check_character_condition(
        const Character& /*you*/, const bool /*active*/, const cond_params& /*params*/) const
        -> bool {
        return false;
    }
    virtual auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool {
        return false;
    }
};

class enchantment_condition_lua: public virtual enchantment_condition_function {
private:
    std::string name;
    sol::protected_function generic_func;
    sol::protected_function character_func;
    sol::protected_function item_func;
    sol::protected_function item_character_func;

public:
    enchantment_condition_lua(
        const std::string name, sol::protected_function&& generic,
        sol::protected_function&& character, sol::protected_function&& item,
        sol::protected_function&& item_character)
        : name(name),
          generic_func(std::move(generic)),
          character_func(std::move(character)),
          item_func(std::move(item)),
          item_character_func(std::move(item_character)) {}

    virtual auto check_item_condition(const item& it, const cond_params& params) const
        -> bool override;
    virtual auto check_item_character_condition(
        const Character& you, const item& it, const cond_params& params) const -> bool override;
    virtual auto check_character_condition(
        const Character& you, const bool active, const cond_params& params) const -> bool override;
    virtual auto check_generic_condition(const bool active, const cond_params& params) const
        -> bool override;
};

enum enchantment_condition_type : unsigned int {
    GLOBAL,
    ITEM,
    ITEM_CHARACTER,
    CHARACTER,
    NUM_CONDITIONS
};

class enchantment_condition {
public:
    enchantment_condition() = default;

    void load(const JsonObject& jo, const std::string& src);
    void check() const;

    static auto get_all() -> std::vector<enchantment_condition>;

    static void reset();

    auto item_condition(const item& it) const -> bool;
<<<<<<< HEAD
    auto item_character_condition(const Character& who, const item& it) const -> bool;
    auto character_condition(const Character& who, const bool active) const -> bool;
=======
    auto item_character_condition(const Character& you, const item& it) const -> bool;
    auto character_condition(const Character& you, const bool active) const -> bool;
>>>>>>> upstream/main
    auto generic_condition(const bool active) const -> bool;

    // Generic Factory stuff
    enchantment_condition_id id;
    bool was_loaded = false;

    // Should check_item_condition or check_generic_condition be called?
    enchantment_condition_type cond_type;

    // String used as key for condition_function map
    std::string condition_function;

    // String map used as parameter for a condition function.
    cond_params condition_parameters;

    // String used for display of enchantment conditions in item info
    translation condition_info;
    // First: String id of the condition function
    // Second: The condition, called via check_item_condition for item conditions
    // Or check_generic_condition for everything else
    static std::map<std::string, std::shared_ptr<enchantment_condition_function>>
        condition_functions;
};

template <> struct enum_traits<enchantment_condition_type> {
    static constexpr enchantment_condition_type last = enchantment_condition_type::NUM_CONDITIONS;
};
