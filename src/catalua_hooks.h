#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "catalua_sol_fwd.h"

namespace cata
{

struct lua_state;

struct hook_opts {
    bool exit_early = false;
    lua_state *state = nullptr;
};

/// Run Lua hooks registered with given name.
/// Register hooks with an empty table in `init_global_state_tables` first.
///
/// Hooks are registered in Lua via `table.insert( game.hooks.<hook_name>, ... )`.
/// Each hook entry can be either:
/// - legacy function: `function( params ) ... end`
/// - table: `{ mod_id = "...", priority = 10, fn = function( params ) ... end }`
///
/// During execution, `params.results` is a table shared by all hooks, and `params.prev`
/// contains the previous hook's return value.
/// Returns `params.results`.
auto run_hooks( std::string_view hook_name,
                std::function < auto( sol::table &params ) -> void > init = nullptr,
const hook_opts &opts = {} ) -> sol::table;

/// Run the per-topic dialogue callback registered as `game.dialogue_functions[topic_id]`, if any.
///
/// Unlike `run_hooks( "on_dialogue_option", ... )`, which fires for every dialogue response,
/// the callback table is keyed by the id of the talk topic the selected response leads to,
/// so no Lua code runs unless a callback is registered for that exact topic.
///
/// The callback receives a `params` table pre-filled by `init` (conventionally `npc` and
/// `next_topic`) and may return a string with a talk topic id to redirect the conversation;
/// an empty or non-string return value keeps the topic from the JSON definition.
auto run_dialogue_callback( const std::string &topic_id,
                            std::function < auto( sol::table &params ) -> void > init = nullptr )
-> std::optional<std::string>;

/// Return whether a hook currently has registered entries without building params/results tables.
auto has_hooks( std::string_view hook_name, const hook_opts &opts = {} ) -> bool;

/// Returns the hook results directly, to simplify.
auto get_hook_results( const sol::table &hook_results ) -> std::vector<sol::object>;

/// Define all hooks that are used in the game.
void define_hooks( lua_state &state );

} // namespace cata
