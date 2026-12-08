#pragma once

#include "character.h"

#include <optional>

class item;

/// Values the game applied when a comestible was consumed, Lua overrides and
/// enchantments included.
struct consumed_values {
    int kcal = 0;
    int thirst = 0;
    int fun = 0;
    int fun_max = 0;
};

/// Must be called before the meal enters the consumption history: the
/// monotony penalty reads the history, and `Character::modify_morale` applies
/// this value.
auto applied_fun_for(const Character& who, const item& food, const consume_overrides& overrides)
    -> consumed_values;

/// Parenteral (NO_INGEST) medication applies no nutrition or thirst; call it
/// before the medication's effects are applied.
auto consumed_med_values(const Character& who, const item& med, const consume_overrides& overrides)
    -> consumed_values;

/// What a comestible is worth to a character before it is consumed.
struct consume_values {
    int kcal = 0;
    int thirst = 0;
    int fun = 0;
    int fun_max = 0;
    /// The members Lua set, for callers that treat them differently from the
    /// computed values (a displayed 0, NPC heuristics).
    consume_overrides overrides;
};

/// The values computed from @p food, replaced by the members of @p overrides
/// that are set. All zero when @p food is not comestible.
auto resolve_consume_values(
    const Character& who, const item& food, const consume_overrides& overrides) -> consume_values;

/// Only the members set by the `on_character_get_consume_values` hook and the
/// `on_get_consume_values` item callback. Computes nothing when neither is
/// registered, so prefer it when the computed values are not needed.
auto query_consume_overrides(const Character& who, const item& food) -> consume_overrides;

/// The single source of a comestible's values: computed, then changed by
/// `query_consume_overrides`. Used to display, to choose and to consume, so the
/// hook and callback may not have side effects.
auto effective_consume_values(const Character& who, const item& food) -> consume_values;

/// Starts from `query_consume_overrides`, then applies the try-consume hook and the
/// item callback. Returns std::nullopt when either one denies the consume.
auto run_try_consume_callbacks(Character& who, item& food) -> std::optional<consume_overrides>;

/// @p applied carries the values the game applied; return values are ignored.
auto run_consume_callbacks(Character& who, item& food, const consumed_values& applied) -> void;
