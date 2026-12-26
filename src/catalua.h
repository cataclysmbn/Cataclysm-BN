#pragma once

#include "calendar.h"
#include "character.h"
#include "math/point.h"
#include "type_id.h"
#include <memory>
#include <filesystem>
#include <span>

class lua_monster_callback_actor;
class Item_factory;
class item;
class map;
class mapgen_constructor;
class player;
class player_activity;
class world;

namespace cata
{
struct lua_state;
struct lua_state_deleter {
    void operator()( lua_state *state ) const;
};

bool has_lua();
int get_lua_api_version();
std::string get_lapi_version_string();
void startup_lua_test();
auto generate_lua_docs( const std::filesystem::path &script_path,
                        const std::filesystem::path &to ) -> bool;
void show_lua_console();
void reload_lua_code();
void debug_write_lua_backtrace( std::ostream &out );

bool save_world_lua_state( const world *world, const std::string &path );
bool load_world_lua_state( const world *world, const std::string &path );

std::unique_ptr<lua_state, lua_state_deleter> make_wrapped_state();

void init_global_state_tables( lua_state &state, const std::vector<mod_id> &modlist );
void set_mod_being_loaded( lua_state &state, const mod_id &mod );
void clear_mod_being_loaded( lua_state &state );
void run_mod_preload_script( lua_state &state, const mod_id &mod );
void run_mod_finalize_script( lua_state &state, const mod_id &mod );
void run_mod_main_script( lua_state &state, const mod_id &mod );
void run_on_game_load_hooks( lua_state &state );
void run_on_game_save_hooks( lua_state &state );
void run_on_every_x_hooks( lua_state &state );
auto run_lua_examine( const std::string &callback_id, player &who,
                      const tripoint_bub_ms &pos ) -> void;
struct lua_harvest_options {
    /// Name in `game.harvest_functions` (without the "lua:" prefix).
    std::string callback_id;
    player &who;
    const tripoint_bub_ms &pos;
    item &seed;
    /// True when a farm-zone activity harvests the plant.
    bool from_activity = false;
};
/// The callback replaces the hardcoded harvest and must replace the grown
/// plant furniture.
auto run_lua_harvest( const lua_harvest_options &opts ) -> void;
auto run_lua_addiction_withdrawal( const std::string &callback_id, Character &who,
                                   const addiction &add ) -> void;
/// Runs the `on_construction_complete` hooks, then `on_complete` from
/// `game.construction_functions[id]` if it is set for this construction.
/// If the construction was refused at its last step (`succeeded` is false), runs
/// `on_construction_fail` and `on_fail` instead.
auto run_lua_construction_finished( const construction_id &built, Character &who,
                                    const tripoint_abs_ms &pos, bool succeeded ) -> void;
enum class trigger_zone_event : int { enter, exit };
/// Runs the `on_character_enter_trigger_zone` or `on_character_exit_trigger_zone` hooks, then
/// the callback that the zone has for this event, if any.
auto run_lua_trigger_zone_event( trigger_zone_event event, const trigger_zone_id &zone,
                                 Character &who ) -> void;
auto get_lua_activity_on_finish( const player_activity &act ) -> std::string;
auto get_lua_activity_on_turn( const player_activity &act ) -> std::string;
auto run_lua_activity_callback( const std::string &callback_id, player &who,
                                player_activity &act ) -> void;
auto get_lua_callback( lua_state &state, const std::string table_name,
                       const std::string &callback_id ) -> sol::protected_function;
void run_on_mapgen_postprocess_hooks( lua_state &state, mapgen_constructor &m,
                                      const tripoint_abs_omt &p,
                                      const time_point &when );

/** Single item passed to run_on_mapgen_postprocess_hooks_batch(). */
struct mapgen_hook_batch_item {
    tripoint_abs_omt omt_pos;
    time_point when;
    /// The hooks of this tile draw from an engine with this seed.
    unsigned int seed;
};

/**
 * Batch variant of run_on_mapgen_postprocess_hooks().
 *
 * Amortises Lua table allocation and hook-table lookup over the whole batch:
 * the params table is created once, params["map"] is set once (the pointer
     * remains valid while bind_existing_submaps() rebinds the underlying data),
 * and the hook table is resolved once.  The results table is omitted entirely
 * because on_mapgen_postprocess callers discard the return value.
 *
     * All items must belong to the same bound dimension of constructor.
     */
void run_on_mapgen_postprocess_hooks_batch( lua_state &state, mapgen_constructor &constructor,
        std::span<const mapgen_hook_batch_item> items );

/** Return true if at least one on_mapgen_postprocess hook is registered. */
bool has_mapgen_postprocess_hooks( lua_state &state );
void reg_lua_icallback_actors( lua_state &state, Item_factory &ifactory );
void resolve_extra_lua_callbacks();

} // namespace cata
