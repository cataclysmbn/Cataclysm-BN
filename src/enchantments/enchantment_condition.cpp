#include "enchantment_condition.h"

#include "catalua/catalua_impl.h"
#include "character.h"
#include "debug.h"
#include "generic_readers.h"
#include "item.h"
#include "type_id_implement.h"
#include "utils/assign.h"
#include "utils/generic_factory.h"

#include <memory>
#include <optional>
#include <vector>

namespace {
generic_factory<enchantment_condition> all_enchantment_conditions(
    "Enchantment conditions", "enchantment_condition");
void reset_condition_functions();

/// Lua can register functions after the data checks, so an unknown name is only reported here.
auto get_condition_function(const enchantment_condition& cond)
    -> const enchantment_condition_function& {
    const auto found = enchantment_condition::condition_functions.find(cond.condition_function);
    if (found != enchantment_condition::condition_functions.end()) { return *found->second; }
    debugmsg("Enchantment condition %s has unknown condition_function `%s`, it will never trigger.",
             cond.id.str(), cond.condition_function);
    static const auto never = enchantment_condition_function();
    return never;
}
} // namespace

IMPLEMENT_STRING_AND_INT_IDS(enchantment_condition, all_enchantment_conditions);

void enchantment_condition::load(const JsonObject& jo, const std::string& /*src*/) {
    mandatory(jo, was_loaded, "condition_type", cond_type,
              enum_flags_reader<enchantment_condition_type>("enchantment_condition_type"));
    mandatory(jo, was_loaded, "condition_function", condition_function);
    mandatory(jo, was_loaded, "condition_info", condition_info);
    optional(jo, was_loaded, "condition_parameters", condition_parameters);
}

void enchantment_condition::check() const {
    if (condition_function == "variable") {
        if (!condition_parameters.contains("var_name")) {
            debugmsg(
                "Enchantment condition %s has condition type `variable` but lacks required parameter `var_name`.",
                id.str());
        }
        if (!condition_parameters.contains("var_value")) {
            debugmsg(
                "Enchantment condition %s has condition type `variable` but lacks required parameter `var_value`.",
                id.str());
        }
    }
}
auto enchantment_condition::get_all() -> std::vector<enchantment_condition> {
    return all_enchantment_conditions.get_all();
}

void enchantment_condition::reset() { reset_condition_functions(); }

auto enchantment_condition::item_condition(const item& it) const -> bool {
    return get_condition_function(*this).check_item_condition(it, condition_parameters);
}

auto enchantment_condition::item_character_condition(const Character& you, const item& it) const
    -> bool {
    return get_condition_function(*this)
        .check_item_character_condition(you, it, condition_parameters);
}

auto enchantment_condition::character_condition(const Character& you, const bool active) const
    -> bool {
    return get_condition_function(*this)
        .check_character_condition(you, active, condition_parameters);
}

auto enchantment_condition::generic_condition(const bool active) const -> bool {
    return get_condition_function(*this).check_generic_condition(active, condition_parameters);
}

// condition_type enum stuff

namespace io {
template <>
auto enum_to_string<enchantment_condition_type>(enchantment_condition_type data) -> std::string {
    switch (data) {
        case enchantment_condition_type::CHARACTER:
            return "character";
        case enchantment_condition_type::ITEM:
            return "item";
        case enchantment_condition_type::ITEM_CHARACTER:
            return "item_and_character";
        case enchantment_condition_type::GLOBAL:
            return "global";
        case enchantment_condition_type::NUM_CONDITIONS:
            break;
    }
    debugmsg("Invalid enchantment_condition_type; Defaulting to `global`");
    return "global";
}
} // namespace io

namespace {
// Condition classes + Hardcode Condition Map
class enchantment_condition_always: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return true;
    }
};

class enchantment_condition_dawn: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return is_dawn(calendar::turn);
    }
};

class enchantment_condition_day: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return is_day(calendar::turn);
    }
};

class enchantment_condition_dusk: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return is_dusk(calendar::turn);
    }
};

class enchantment_condition_night: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return is_night(calendar::turn);
    }
};

class enchantment_condition_active: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool active, const cond_params& /*params*/) const
        -> bool override {
        return active;
    }
};

class enchantment_condition_inactive: public virtual enchantment_condition_function {
public:
    auto check_generic_condition(const bool active, const cond_params& /*params*/) const
        -> bool override {
        return !active;
    }
};

class enchantment_condition_inside: public virtual enchantment_condition_function {
public:
    auto check_character_condition(
        const Character& you, const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return !get_map().is_outside(you.bub_pos());
    }
};

class enchantment_condition_outside: public virtual enchantment_condition_function {
public:
    auto check_character_condition(
        const Character& you, const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return get_map().is_outside(you.bub_pos());
    }
};

class enchantment_condition_underground: public virtual enchantment_condition_function {
public:
    auto check_character_condition(
        const Character& you, const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return you.bub_pos().z() < 0;
    }
};

class enchantment_condition_aboveground: public virtual enchantment_condition_function {
public:
    auto check_character_condition(
        const Character& you, const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return you.bub_pos().z() >= 0;
    }
};

class enchantment_condition_underwater: public virtual enchantment_condition_function {
public:
    auto check_character_condition(
        const Character& you, const bool /*active*/, const cond_params& /*params*/) const
        -> bool override {
        return get_map().is_divable(you.bub_pos());
    }
};

class enchantment_condition_has: public virtual enchantment_condition_function {
public:
    auto check_item_character_condition(
        const Character& you, const item& it, const cond_params& /*params*/) const
        -> bool override {
        return you.has_item(it);
    }
};

class enchantment_condition_wield: public virtual enchantment_condition_function {
public:
    auto check_item_character_condition(
        const Character& you, const item& it, const cond_params& /*params*/) const
        -> bool override {
        return you.is_wielding(it);
    }
};

class enchantment_condition_worn: public virtual enchantment_condition_function {
public:
    auto check_item_character_condition(
        const Character& you, const item& it, const cond_params& /*params*/) const
        -> bool override {
        return you.is_worn(it);
    }
};

class enchantment_condition_variable: public virtual enchantment_condition_function {
public:
    auto check_item_condition(const item& it, const cond_params& params) const -> bool override {
        return it.get_var(params.at("var_name"), "") == params.at("var_value");
    }
    auto check_character_condition(
        const Character& you, bool /*active*/, const cond_params& params) const -> bool override {
        return you.get_value(params.at("var_name")) == params.at("var_value");
    }
};
} // namespace

auto enchantment_condition_lua::check_item_character_condition(
    const Character& you, const item& it, const cond_params& cond_parameters) const -> bool {
    if (item_character_func == sol::lua_nil) {
        debugmsg(
            "Enchantment condition %s was called for `item_and_character` function. But it has none, it will never trigger.",
            name);
        return false;
    }
    try {
        sol::state_view lua(item_character_func.lua_state());
        auto params = lua.create_table();
        params["you"] = &you;
        params["guy"] = &you; // DEPRECATED: use `you` instead
        params["item"] = &it;
        params["condition_parameters"] = sol::as_table(cond_parameters);
        sol::protected_function_result res = item_character_func(params);
        check_func_result(res);
        bool ret = res;
        return ret;
    } catch (std::runtime_error& e) {
        debugmsg("Failed to run enchantment condition %s for `item_and_character`: %s", name,
                 e.what());
        return false;
    }
}
auto enchantment_condition_lua::check_item_condition(
    const item& it, const cond_params& cond_parameters) const -> bool {
    if (item_func == sol::lua_nil) {
        debugmsg(
            "Enchantment condition %s was called for `item` function. But it has none, it will never trigger.",
            name);
        return false;
    }
    try {
        sol::state_view lua(item_func.lua_state());
        auto params = lua.create_table();
        params["item"] = &it;
        params["condition_parameters"] = sol::as_table(cond_parameters);
        sol::protected_function_result res = item_func(params);
        check_func_result(res);
        bool ret = res;
        return ret;
    } catch (std::runtime_error& e) {
        debugmsg("Failed to run enchantment condition %s for `item`: %s", name, e.what());
        return false;
    }
}
auto enchantment_condition_lua::check_character_condition(
    const Character& you, const bool active, const cond_params& cond_parameters) const -> bool {
    if (character_func == sol::lua_nil) {
        debugmsg(
            "Enchantment condition %s was called for `character` function. But it has none, it will never trigger.",
            name);
        return false;
    }
    try {
        sol::state_view lua(character_func.lua_state());
        auto params = lua.create_table();
        params["you"] = &you;
        params["guy"] = &you; // DEPRECATED: use `you` instead
        params["active"] = active;
        params["condition_parameters"] = sol::as_table(cond_parameters);
        sol::protected_function_result res = character_func(params);
        check_func_result(res);
        bool ret = res;
        return ret;
    } catch (std::runtime_error& e) {
        debugmsg("Failed to run enchantment condition %s for `character`: %s", name, e.what());
        return false;
    }
}
auto enchantment_condition_lua::check_generic_condition(
    const bool active, const cond_params& cond_parameters) const -> bool {
    if (generic_func == sol::lua_nil) {
        debugmsg(
            "Enchantment condition %s was called for `global` function. But it has none, it will never trigger.",
            name);
        return false;
    }
    try {
        sol::state_view lua(generic_func.lua_state());
        auto params = lua.create_table();
        params["active"] = active;
        params["condition_parameters"] = sol::as_table(cond_parameters);
        sol::protected_function_result res = generic_func(params);
        check_func_result(res);
        bool ret = res;
        return ret;
    } catch (std::runtime_error& e) {
        debugmsg("Failed to run enchantment condition %s for `global`: %s", name, e.what());
        return false;
    }
}

// Both this and the function below have to match
auto enchantment_condition::condition_functions = std::map<
    std::string, std::shared_ptr<enchantment_condition_function>>{
    {"always", std::make_shared<enchantment_condition_always>()},
    {"dawn", std::make_shared<enchantment_condition_dawn>()},
    {"day", std::make_shared<enchantment_condition_day>()},
    {"dusk", std::make_shared<enchantment_condition_dusk>()},
    {"night", std::make_shared<enchantment_condition_night>()},
    {"active", std::make_shared<enchantment_condition_active>()},
    {"inactive", std::make_shared<enchantment_condition_inactive>()},
    {"inside", std::make_shared<enchantment_condition_inside>()},
    {"outside", std::make_shared<enchantment_condition_outside>()},
    {"underground", std::make_shared<enchantment_condition_underground>()},
    {"aboveground", std::make_shared<enchantment_condition_aboveground>()},
    {"underwater", std::make_shared<enchantment_condition_underwater>()},
    {"has", std::make_shared<enchantment_condition_has>()},
    {"wield", std::make_shared<enchantment_condition_wield>()},
    {"worn", std::make_shared<enchantment_condition_worn>()},
    {"variable", std::make_shared<enchantment_condition_variable>()}};

namespace {

void reset_condition_functions() {
    // Reset to original state as it is populated during loading
    enchantment_condition::condition_functions = std::map<
        std::string, std::shared_ptr<enchantment_condition_function>>{
        {"always", std::make_shared<enchantment_condition_always>()},
        {"dawn", std::make_shared<enchantment_condition_dawn>()},
        {"day", std::make_shared<enchantment_condition_day>()},
        {"dusk", std::make_shared<enchantment_condition_dusk>()},
        {"night", std::make_shared<enchantment_condition_night>()},
        {"active", std::make_shared<enchantment_condition_active>()},
        {"inactive", std::make_shared<enchantment_condition_inactive>()},
        {"inside", std::make_shared<enchantment_condition_inside>()},
        {"outside", std::make_shared<enchantment_condition_outside>()},
        {"underground", std::make_shared<enchantment_condition_underground>()},
        {"aboveground", std::make_shared<enchantment_condition_aboveground>()},
        {"underwater", std::make_shared<enchantment_condition_underwater>()},
        {"has", std::make_shared<enchantment_condition_has>()},
        {"wield", std::make_shared<enchantment_condition_wield>()},
        {"worn", std::make_shared<enchantment_condition_worn>()},
        {"variable", std::make_shared<enchantment_condition_variable>()}};
}

} // namespace
