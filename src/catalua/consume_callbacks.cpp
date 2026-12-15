#include "catalua/consume_callbacks.h"

#include "catalua/catalua_icallback_actor.h"
#include "catalua_hooks.h"
#include "catalua_sol.h"
#include "character.h"
#include "flag.h"
#include "item.h"
#include "itype.h"
#include "type_id.h"

namespace {

const auto ench_val_FOOD_FUN = enchantment_value_id("FOOD_FUN");

/// Sets the params shared by the pre-consume hooks, with @p overrides applied.
auto set_consume_params(
    sol::table& params, Character& who, item& food, const consume_overrides& overrides) -> void {
    const auto values = resolve_consume_values(who, food, overrides);
    params["char"] = &who;
    params["item"] = &food;
    params["nutrition"] = values.kcal;
    params["thirst"] = values.thirst;
    params["fun"] = values.fun;
    params["fun_max"] = values.fun_max;
}

/// Copies the override fields present in a hook's returned table.
auto read_overrides(const sol::table& results, consume_overrides& overrides) -> void {
    if (const auto kcal = results.get<sol::optional<int>>("nutrition")) {
        overrides.kcal = kcal.value();
    }
    if (const auto quench = results.get<sol::optional<int>>("thirst")) {
        overrides.thirst = quench.value();
    }
    if (const auto fun = results.get<sol::optional<int>>("fun")) { overrides.fun = fun.value(); }
    if (const auto fun_max = results.get<sol::optional<int>>("fun_max")) {
        overrides.fun_max = fun_max.value();
    }
    if (const auto skip = results.get<sol::optional<bool>>("skip_cannibalism")) {
        overrides.skip_cannibalism = skip.value();
    }
}

} // namespace

auto resolve_consume_values(
    const Character& who, const item& food, const consume_overrides& overrides) -> consume_values {
    if (!food.is_comestible()) { return {.overrides = overrides}; }
    const auto fun = who.fun_for(food);
    return {
        .kcal = overrides.kcal ? *overrides.kcal : who.compute_effective_nutrients(food).kcal,
        .thirst = overrides.thirst.value_or(food.get_comestible()->quench),
        .fun = overrides.fun.value_or(fun.first),
        .fun_max = overrides.fun_max.value_or(fun.second),
        .overrides = overrides,
    };
}

auto query_consume_overrides(const Character& who, const item& food) -> consume_overrides {
    auto overrides = consume_overrides{};
    if (!food.is_comestible()) { return overrides; }
    // Lua usertypes are non-const; the hook and callback are documented as read-only.
    auto& lua_who = const_cast<Character&>(who);
    auto& lua_food = const_cast<item&>(food);
    if (cata::has_hooks("on_character_get_consume_values")) {
        const auto& hook_results = cata::run_hooks(
            "on_character_get_consume_values",
            [&](sol::table& params) { set_consume_params(params, lua_who, lua_food, overrides); },
            {.exit_early = true});
        read_overrides(hook_results, overrides);
    }
    if (const lua_iconsume_actor* iconsume_cb = food.type->iconsume_callbacks) {
        iconsume_cb->call_on_get_consume_values(lua_who, lua_food, overrides);
    }
    return overrides;
}

auto effective_consume_values(const Character& who, const item& food) -> consume_values {
    return resolve_consume_values(who, food, query_consume_overrides(who, food));
}

auto applied_fun_for(const Character& who, const item& food, const consume_overrides& overrides)
    -> consumed_values {
    const auto values = resolve_consume_values(who, food, overrides);
    // Same expression as Character::modify_morale, so rounding matches.
    const auto fun = values.fun + who.bonus_from_enchantments(values.fun, ench_val_FOOD_FUN);
    return {.fun = static_cast<int>(fun), .fun_max = values.fun_max};
}

auto consumed_med_values(const Character& who, const item& med, const consume_overrides& overrides)
    -> consumed_values {
    auto applied = applied_fun_for(who, med, overrides);
    if (med.has_flag(flag_NO_INGEST)) { return applied; }
    const auto values = resolve_consume_values(who, med, overrides);
    applied.kcal = values.kcal;
    applied.thirst = values.thirst;
    return applied;
}

auto run_try_consume_callbacks(Character& who, item& food) -> std::optional<consume_overrides> {
    auto overrides = query_consume_overrides(who, food);
    if (cata::has_hooks("on_character_try_consume")) {
        const auto& hook_results = cata::run_hooks(
            "on_character_try_consume",
            [&](sol::table& params) { set_consume_params(params, who, food, overrides); },
            {.exit_early = true});
        if (!hook_results.get_or("allowed", true)) { return std::nullopt; }
        read_overrides(hook_results, overrides);
    }

    if (const lua_iconsume_actor* iconsume_cb = food.type->iconsume_callbacks) {
        if (!iconsume_cb->call_on_try_consume(who, food, overrides)) { return std::nullopt; }
    }
    return overrides;
}

auto run_consume_callbacks(Character& who, item& food, const consumed_values& applied) -> void {
    if (cata::has_hooks("on_character_consume")) {
        cata::run_hooks("on_character_consume", [&](sol::table& params) {
            params["char"] = &who;
            params["item"] = &food;
            params["nutrition"] = applied.kcal;
            params["thirst"] = applied.thirst;
            params["fun"] = applied.fun;
            params["fun_max"] = applied.fun_max;
        });
    }
    if (const lua_iconsume_actor* iconsume_cb = food.type->iconsume_callbacks) {
        iconsume_cb->call_on_consume(who, food, applied);
    }
}
