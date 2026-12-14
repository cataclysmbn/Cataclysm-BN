#include "catalua.h"

#include "debug.h"

#include <algorithm>
#include <clocale>
#include <functional>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "enchantments/enchantment_condition.h"
#include "iexamine.h"
#include "monster.h"
#include "monstergenerator.h"
#include "craft/recipe_dictionary.h"
#include "sol/sol.hpp"
#include "math/rng_scope.h"
#include "trap.h"
#include "type_id.h"

constexpr int LUA_API_VERSION = 2;

#include "action_time_scale.h"
#include "avatar.h"
#include "bionics.h"
#include "catalua_console.h"
#include "catalua/catalua_coord.h"
#include "catalua_hooks.h"
#include "catalua/catalua_icallback_actor.h"
#include "catalua/catalua_impl.h"
#include "catalua/catalua_readonly.h"
#include "catalua_serde.h"
#include "catalua_sol.h"
#include "construction.h"
#include "filesystem.h"
#include "fstream_utils.h"
#include "init.h"
#include "item_factory.h"
#include "json.h"
#include "catalua/lua_action_menu.h"
#include "catalua/lua_sidebar_widgets.h"
#include "map/map.h"
#include "map/trigger_zones.h"
#include "mapgen/mapgen_async.h"
#include "mapgen/mapgen_constructor.h"
#include "messages.h"
#include "mod_manager.h"
#include "mutation.h"
#include "utils/path_info.h"
#include "player_activity.h"
#include "math/point.h"
#include "worldfactory.h"

namespace cata
{

namespace
{

constexpr std::string_view lua_activity_data_prefix = "lua_activity_data:";
constexpr std::string_view lua_activity_on_finish_prefix = "lua_activity_on_finish:";
constexpr std::string_view lua_activity_on_turn_prefix = "lua_activity_on_turn:";

auto get_lua_activity_prefixed_value( const player_activity &act,
                                      const std::string_view prefix ) -> std::string
{
    namespace ranges = std::ranges;
    const auto iter = ranges::find_if( act.str_values, [prefix]( const std::string & value ) {
        return value.starts_with( prefix );
    } );
    if( iter == act.str_values.end() ) {
        return {};
    }
    return iter->substr( prefix.size() );
}

} // namespace

std::string get_lapi_version_string()
{
    return string_format( "%d", get_lua_api_version() );
}

void startup_lua_test()
{
    sol::state lua = make_lua_state();
    std::string lua_startup_script = PATH_INFO::datadir() + "raw/on_game_start.lua";
    try {
        run_lua_script( lua, lua_startup_script );
    } catch( std::runtime_error &e ) {
        debugmsg( "%s", e.what() );
    }
}

auto generate_lua_docs( const std::filesystem::path &script_path,
                        const std::filesystem::path &to ) -> bool
{
    // Force C locale for consistent string sorting in Lua (strcoll dependency)
    const auto *prev_locale_ptr = std::setlocale( LC_ALL, nullptr );
    const auto prev_locale = std::string{ prev_locale_ptr ? prev_locale_ptr : "" };
    std::setlocale( LC_ALL, "C" );

    sol::state lua = make_lua_state();
    lua.globals()["doc_gen_func"] = lua.create_table();
    lua.globals()["print"] = [&]( const sol::variadic_args & va ) {
        for( auto it : va ) {
            const auto str = lua["tostring"]( it ).get<std::string>();
            std::cout << str;
        }
        std::cout << std::endl;
    };
    lua.globals()["package"]["path"] = string_format(
                                           "%1$s/?.lua;%1$s/?/init.lua;%2$s/?.lua;%2$s/?/init.lua",
                                           PATH_INFO::datadir() + "/lua", PATH_INFO::datadir() + "/raw"
                                       );

    try {
        run_lua_script( lua, script_path.string() );
        sol::protected_function doc_gen_func = lua["doc_gen_func"]["impl"];
        sol::protected_function_result res = doc_gen_func();
        check_func_result( res );
        const auto ret = res.get<std::string>();
        write_to_file( to.string(), [&]( std::ostream & s ) -> void {
            s << ret;
        } );
    } catch( std::runtime_error &e ) {
        cata_printf( "%s\n", e.what() );
        std::setlocale( LC_ALL, prev_locale.c_str() );
        return false;
    }
    std::setlocale( LC_ALL, prev_locale.c_str() );
    return true;
}

void show_lua_console()
{
    cata::show_lua_console_impl();
}

void reload_lua_code()
{
    cata::lua_state &state = *DynamicDataLoader::get_instance().lua;
    const auto &packs = world_generator->active_world->info->active_mod_order;
    try {
        cata::lua_action_menu::clear_entries();
        const int lua_mods = init::load_main_lua_scripts( state, packs );
        add_msg( m_good, _( "Reloaded %1$d lua mods." ), lua_mods );
    } catch( std::runtime_error &e ) {
        debugmsg( "%s", e.what() );
    }
    clear_mod_being_loaded( state );
    // Refresh the cached flag so worker threads immediately see any change to
    // on_mapgen_postprocess hook registration caused by the reload.
    refresh_mapgen_postprocess_hook_presence( state );
}

void debug_write_lua_backtrace( std::ostream &out )
{
    cata::lua_state *state = DynamicDataLoader::get_instance().lua.get();
    if( !state ) {
        return;
    }
    sol::state container;

    luaL_traceback( container.lua_state(), state->lua.lua_state(), "=== Lua backtrace report ===", 0 );

    const auto data = sol::stack::pop<std::string>( container );
    out << data << '\n';
}

static sol::table get_mod_storage_table( lua_state &state )
{
    return state.lua.globals()["game"]["cata_internal"]["mod_storage"];
}

auto get_active_lua_state() -> lua_state * // *NOPAD*
{
    return DynamicDataLoader::get_instance().lua.get();
}

auto get_lua_callback( lua_state &state, const std::string table_name,
                       const std::string &callback_id ) -> sol::protected_function
{
    const auto maybe_table = state.lua.globals()["game"][table_name].get<sol::optional<sol::table>>();
    if( !maybe_table ) {
        debugmsg( "Lua callback table '%s' is not available", table_name );
        return sol::lua_nil;
    }

    return maybe_table->get_or<sol::protected_function>( callback_id, sol::lua_nil );
}

auto run_lua_callback( const std::string table_name, const std::string &callback_id,
                       const std::function<void( sol::table & )> &fill_params ) -> void
{
    lua_state *state = get_active_lua_state();
    if( state == nullptr ) {
        debugmsg( "Lua callback '%s' requested before Lua state was initialized", callback_id );
        return;
    }

    sol::protected_function callback = get_lua_callback( *state, table_name, callback_id );
    if( callback == sol::lua_nil ) {
        debugmsg( "Lua callback '%s' was not found in game.%s", callback_id, table_name );
        return;
    }

    try {
        auto params = state->lua.create_table();
        fill_params( params );
        sol::protected_function_result res = callback( params );
        check_func_result( res );
    } catch( std::runtime_error &e ) {
        debugmsg( "Failed to run Lua callback '%s' from game.%s: %s", callback_id, table_name,
                  e.what() );
    }
}

auto make_lua_activity_data_table( sol::state &lua, const player_activity &act ) -> sol::table
{
    auto data = lua.create_table();
    const auto data_json = get_lua_activity_prefixed_value( act, lua_activity_data_prefix );
    if( data_json.empty() ) {
        return data;
    }

    auto buffer = std::istringstream{ data_json };
    auto jsin = JsonIn( buffer );
    auto obj = jsin.get_object();
    deserialize_lua_table( data, obj );
    return data;
}

bool save_world_lua_state( const world *world, const std::string &path )
{
    lua_state &state = *DynamicDataLoader::get_instance().lua;

    const mod_management::t_mod_list &mods = world_generator->active_world->info->active_mod_order;
    sol::table t = get_mod_storage_table( state );
    run_on_game_save_hooks( state );
    const auto ret = world->write_to_file( path, [&]( std::ostream & stream ) {
        JsonOut jsout( stream );
        jsout.start_object();
        for( const mod_id &mod : mods ) {
            if( !mod.is_valid() ) {
                // The mod is missing from installation
                continue;
            }
            jsout.member( mod.str() );
            serialize_lua_table( t[mod.str()], jsout );
        }
        jsout.end_object();
    }, "world_lua_state" );
    return ret;
}

bool load_world_lua_state( const world *world, const std::string &path )
{
    lua_state &state = *DynamicDataLoader::get_instance().lua;
    const mod_management::t_mod_list &mods = world_generator->active_world->info->active_mod_order;
    sol::table t = get_mod_storage_table( state );

    const auto ret = world->read_from_file( path, [&]( std::istream & stream ) {
        JsonIn jsin( stream );
        JsonObject jsobj = jsin.get_object();
        jsobj.allow_omitted_members();

        for( const mod_id &mod : mods ) {
            if( !jsobj.has_object( mod.str() ) ) {
                // Mod could have been added to existing save
                continue;
            }
            if( !mod.is_valid() ) {
                // Trying to load without the mod
                continue;
            }
            JsonObject mod_obj = jsobj.get_object( mod.str() );
            deserialize_lua_table( t[mod.str()], mod_obj );
        }
    }, true );

    run_on_game_load_hooks( state );
    return ret;
}

std::unique_ptr<lua_state, lua_state_deleter> make_wrapped_state()
{
    auto state = new lua_state{};
    state->lua = make_lua_state();
    std::unique_ptr<lua_state, lua_state_deleter> ret(
        state,
        lua_state_deleter{}
    );

    sol::state &lua = ret->lua;

    sol::table game_table = lua.create_table();
    lua.globals()["game"] = game_table;

    return ret;
}

void init_global_state_tables( lua_state &state, const std::vector<mod_id> &modlist )
{
    sol::state &lua = state.lua;
    cata::lua_action_menu::clear_entries();

    sol::table active_mods = lua.create_table();
    sol::table mod_runtime = lua.create_table();
    sol::table mod_storage = lua.create_table();
    sol::table hooks = lua.create_table();

    for( size_t i = 0; i < modlist.size(); i++ ) {
        active_mods[ i + 1 ] = modlist[i].str();
        mod_runtime[ modlist[i].str() ] = lua.create_table();
        mod_storage[ modlist[i].str() ] = lua.create_table();
    }

    // Main game data table
    sol::table gt = lua.globals()["game"];

    // Internal table that bypasses read-only facades
    sol::table it = lua.create_table();
    gt["cata_internal"] = it;
    it["active_mods"] = active_mods;
    it["mod_runtime"] = mod_runtime;
    it["mod_storage"] = mod_storage;
    it["hook_test_results"] = lua.create_table();
    it["on_every_x_hooks"] = std::vector<cata::on_every_x_hooks>();
    gt["hooks"] = hooks;

    // Runtime infrastructure
    gt["active_mods"] = make_readonly_table( lua, active_mods );
    gt["mod_runtime"] = make_readonly_table( lua, mod_runtime );
    gt["mod_storage"] = make_readonly_table( lua, mod_storage );
    gt["hooks"] = make_readonly_table( lua, hooks );

    // item functions
    gt["iuse_functions"] = lua.create_table();
    gt["iwieldable_functions"] = lua.create_table();
    gt["iwearable_functions"] = lua.create_table();
    gt["iequippable_functions"] = lua.create_table();
    gt["istate_functions"] = lua.create_table();
    gt["iconsume_functions"] = lua.create_table();
    gt["imelee_functions"] = lua.create_table();
    gt["iranged_functions"] = lua.create_table();
    gt["itrap_functions"] = lua.create_table();
    gt["addiction_functions"] = lua.create_table();
    gt["examine_functions"] = lua.create_table();
    gt["harvest_functions"] = lua.create_table();
    gt["activity_functions"] = lua.create_table();

    gt["recipe_functions"] = lua.create_table();
    gt["construction_functions"] = lua.create_table();
    gt["trigger_zone_functions"] = lua.create_table();

    // dialogue callbacks, keyed by the id of the talk topic the selected response leads to
    gt["dialogue_functions"] = lua.create_table();

    // bionic/mutation functions
    gt["bionic_functions"] = lua.create_table();
    gt["mutation_functions"] = lua.create_table();
    gt["horde_behaviours"] = lua.create_table();

    // mapgen functions
    gt["mapgen_functions"] = lua.create_table();

    // monster / npc functions
    gt["monster_ai_functions"] = lua.create_table();
    gt["monster_attitude_functions"] = lua.create_table();
    gt["monster_functions"] = lua.create_table();
    gt["npc_ai_functions"] = lua.create_table();

    // enchanter functions
    gt["enchanter_can_make"] = lua.create_table();
    gt["enchanter_can_use_on"] = lua.create_table();

    // spell functions
    gt["spell_functions"] = lua.create_table();

    // hooks
    cata::define_hooks( state );

    gt["add_hook"] = [&lua]( const std::string & hook_name, const sol::object & entry ) {
        auto *L = lua.lua_state();
        sol::table hooks_table = lua["game"]["hooks"];
        sol::optional<sol::table> maybe_hook_list = hooks_table[hook_name];

        if( !maybe_hook_list ) {
            debugmsg( "Invalid hook name: %s", hook_name );
            return;
        }

        sol::table hook_list = *maybe_hook_list;

        const auto current_mod = lua["game"]["current_mod"];
        const auto mod_id = current_mod.valid() && current_mod.get_type() == sol::type::string
                            ? current_mod.get<std::string>()
                            : "<unknown>";

        const auto is_function = entry.is<sol::function>() || entry.is<sol::protected_function>();
        if( is_function ) {
            auto new_entry = lua.create_table();
            new_entry["mod_id"] = mod_id;
            new_entry["priority"] = 0;
            new_entry["fn"] = entry;

            sol::stack::push( L, hook_list );
            const auto next_index = static_cast<int>( lua_rawlen( L, -1 ) ) + 1;
            lua_pop( L, 1 );

            hook_list.set( next_index, new_entry );
            return;
        }

        if( entry.is<sol::table>() ) {
            auto tbl = entry.as<sol::table>();
            const auto has_mod_id = tbl["mod_id"].valid() && tbl["mod_id"].get_type() != sol::type::lua_nil;
            if( !has_mod_id ) {
                tbl["mod_id"] = mod_id;
            }

            sol::stack::push( L, hook_list );
            const auto next_index = static_cast<int>( lua_rawlen( L, -1 ) ) + 1;
            lua_pop( L, 1 );

            hook_list.set( next_index, tbl );
            return;
        }

        debugmsg( "add_hook expects function or table entry, got type: %s for hook: %s",
                  sol::type_name( lua, entry.get_type() ).c_str(), hook_name.c_str() );
    };

    gt["add_lua_condition"] = [&lua]( const std::string & condition_name, const sol::object & entry ) {
        if( entry.is<sol::table>() ) {
            auto table = entry.as<sol::table>();
            sol::protected_function global = sol::lua_nil;
            sol::protected_function item = sol::lua_nil;
            sol::protected_function character = sol::lua_nil;
            sol::protected_function item_and_character = sol::lua_nil;
            if( table["global"].valid() ) {
                if( table["global"].get_type() == sol::type::function ) {
                    global = table["global"].get_or<sol::function>( sol::lua_nil );
                } else {
                    debugmsg( "add_lua_condition table value `global` expects function, got type: %s for condition: %s",
                              sol::type_name( lua, table["global"].get_type() ).c_str(), condition_name.c_str() );
                }
            }
            if( table["item"].valid() ) {
                if( table["item"].get_type() == sol::type::function ) {
                    item = table["item"].get_or<sol::function>( sol::lua_nil );
                } else {
                    debugmsg( "add_lua_condition table value `item` expects function, got type: %s for condition: %s",
                              sol::type_name( lua, table["item"].get_type() ).c_str(), condition_name.c_str() );
                }
            }
            if( table["character"].valid() ) {
                if( table["character"].get_type() == sol::type::function ) {
                    character = table["character"].get_or<sol::function>( sol::lua_nil );
                } else {
                    debugmsg( "add_lua_condition table value `character` expects function, got type: %s for condition: %s",
                              sol::type_name( lua, table["character"].get_type() ).c_str(), condition_name.c_str() );
                }
            }
            if( table["item_and_character"].valid() ) {
                if( table["item_and_character"].get_type() == sol::type::function ) {
                    item_and_character = table["item_and_character"].get_or<sol::function>( sol::lua_nil );
                } else {
                    debugmsg( "add_lua_condition table value `item_and_character` expects function, got type: %s for condition: %s",
                              sol::type_name( lua, table["item_and_character"].get_type() ).c_str(), condition_name.c_str() );
                }
            }

            enchantment_condition::condition_functions[condition_name] =
                std::make_shared<enchantment_condition_lua>(
                    condition_name,
                    std::move( global ),
                    std::move( character ),
                    std::move( item ),
                    std::move( item_and_character )
                );
            return;
        }

        debugmsg( "add_lua_condition expects table, got type: %s for condition: %s",
                  sol::type_name( lua, entry.get_type() ).c_str(), condition_name.c_str() );
    };
}

void set_mod_being_loaded( lua_state &state, const mod_id &mod )
{
    sol::state &lua = state.lua;
    lua.globals()["game"]["current_mod"] = mod.str();
    lua.globals()["game"]["current_mod_path"] = mod->path + "/";
    lua.globals()["package"]["path"] =
        string_format(
            "%1$s/?.lua;%1$s/?/init.lua;%2$s/?.lua;%2$s/?/init.lua",
            PATH_INFO::datadir() + "/lua", mod->path
        );
}

void clear_mod_being_loaded( lua_state &state )
{
    sol::state &lua = state.lua;
    lua.globals()["game"]["current_mod"] = sol::nil;
    lua.globals()["game"]["current_mod_path"] = sol::nil;
    lua.globals()["package"]["path"] = sol::nil;
}

void run_mod_preload_script( lua_state &state, const mod_id &mod )
{
    const auto script_path = mod->path + "/" + "preload.lua";

    if( !file_exist( script_path ) ) {
        return;
    }

    run_lua_script( state.lua, script_path );
}

void run_mod_finalize_script( lua_state &state, const mod_id &mod )
{
    const auto script_path = mod->path + "/" + "finalize.lua";

    if( !file_exist( script_path ) ) {
        return;
    }

    run_lua_script( state.lua, script_path );
}

void run_mod_main_script( lua_state &state, const mod_id &mod )
{
    const auto script_path = mod->path + "/" + "main.lua";

    if( !file_exist( script_path ) ) {
        return;
    }

    run_lua_script( state.lua, script_path );
}

namespace
{
// Owning storage for bionic/mutation Lua callback actors.
// Populated during reg_lua_icallback_actors(), resolved during resolve_extra_lua_callbacks().
std::map<std::string, std::unique_ptr<lua_bionic_callback_actor>> bionic_callback_actors;
std::map<std::string, std::unique_ptr<lua_mutation_callback_actor>> mutation_callback_actors;
std::map<std::string, std::unique_ptr<lua_itrap_actor>> lua_itrap_actors;
std::map<std::string, std::unique_ptr<lua_monster_callback_actor>> monster_callback_actors;
std::map<std::string, std::unique_ptr<lua_ispell_actor>> lua_ispell_actors;
std::map<std::string, std::unique_ptr<lua_recipe_actor>> recipe_callback_actors;
} // namespace

namespace
{

struct hook_entry {
    int priority = 0;
    int index = 0;
    bool is_table = false;
    std::string mod_id;
};

struct hook_cache_entry {
    int rawlen = -1;
    std::vector<hook_entry> entries;
};

auto get_hook_cache() -> std::unordered_map<std::string, hook_cache_entry> &
{
    static auto cache = std::unordered_map<std::string, hook_cache_entry> {};
    return cache;
}

auto table_rawlen( sol::state_view lua, const sol::table &t ) -> int
{
    auto *L = lua.lua_state();
    sol::stack::push( L, t );
    const auto len = static_cast<int>( lua_rawlen( L, -1 ) );
    lua_pop( L, 1 );
    return len;
}

auto build_hook_entries( sol::state_view lua, std::string_view hook_name,
                         const sol::table &hooks ) -> std::vector<hook_entry>
{
    auto entries = std::vector<hook_entry> {};

    const int len = table_rawlen( lua, hooks );
    entries.reserve( std::max( 0, len ) );

    auto needs_sort = false;

    for( int idx = 1; idx <= len; ++idx ) {
        try {
            const auto obj = hooks.get_or<sol::object>( idx, sol::lua_nil );
            if( obj == sol::lua_nil ) {
                continue;
            }

            if( obj.is<sol::protected_function>() || obj.is<sol::function>() ) {
                entries.emplace_back( hook_entry{
                    .priority = 0,
                    .index = idx,
                    .is_table = false,
                    .mod_id = "<unknown>",
                } );
                continue;
            }

            if( obj.is<sol::table>() ) {
                const auto tbl = obj.as<sol::table>();

                const auto mod_id = tbl.get_or<std::string>( "mod_id", "<unknown>" );
                const auto priority_obj = tbl.get<sol::optional<int>>( "priority" );
                const auto priority = priority_obj.value_or( 0 );
                const auto hook_obj = tbl.get_or<sol::object>( "fn", sol::lua_nil );

                if( !( hook_obj.is<sol::protected_function>() || hook_obj.is<sol::function>() ) ) {
                    throw std::runtime_error( "invalid hook entry: expected function at key 'fn'" );
                }

                needs_sort = needs_sort || priority != 0;

                entries.emplace_back( hook_entry{
                    .priority = priority,
                    .index = idx,
                    .is_table = true,
                    .mod_id = mod_id,
                } );
                continue;
            }

            throw std::runtime_error( "invalid hook entry: expected function or table" );
        } catch( const std::runtime_error &e ) {
            debugmsg( "Failed to parse hook %s[%d]: %s", hook_name, idx, e.what() );
        }
    }

    if( needs_sort ) {
        std::ranges::stable_sort( entries, std::ranges::greater{}, []( const hook_entry & e ) { return e.priority; } );
    }

    return entries;
}

auto get_hook_entries( sol::state_view lua, std::string_view hook_name,
                       const sol::table &hooks ) -> const std::vector<hook_entry> &
{
    auto &cache = get_hook_cache();
    auto &entry = cache[std::string{ hook_name }];

    const int len = table_rawlen( lua, hooks );
    if( entry.rawlen != len ) {
        entry.rawlen = len;
        entry.entries = build_hook_entries( lua, hook_name, hooks );
    }

    return entry.entries;
}

} // namespace

auto has_hooks( std::string_view hook_name, const hook_opts &opts ) -> bool
{
    auto &state = opts.state ? *opts.state : *DynamicDataLoader::get_instance().lua;
    auto &lua = state.lua;

    const auto maybe_hooks = lua.globals()["game"]["hooks"][hook_name].get<sol::optional<sol::table>>();
    if( !maybe_hooks ) {
        return false;
    }

    const auto &hooks = *maybe_hooks;
    const auto &entries = get_hook_entries( lua, hook_name, hooks );
    return !entries.empty();
}


auto get_hook_results( const sol::table &hook_results ) -> std::vector<sol::object>
{
    std::vector<sol::object> results_vec;
    const int n = hook_results.size();
    for( int i = 1; i <= n; ++i ) {
        sol::optional<sol::table> wrapper = hook_results[i];
        if( !wrapper ) { continue; }

        sol::object result = ( *wrapper )["result"];
        if( result.get_type() == sol::type::nil ) { continue; }

        results_vec.push_back( result );
    }
    return results_vec;
}

auto run_hooks( std::string_view hook_name,
                std::function < auto( sol::table &params ) -> void > init,
                const hook_opts &opts ) -> sol::table
{
    auto &state = opts.state ? *opts.state : *DynamicDataLoader::get_instance().lua;
    auto &lua = state.lua;

    auto params = lua.create_table();
    auto results = lua.create_table();
    results["allowed"] = true;

    params["results"] = results;
    params["prev"] = sol::lua_nil;

    if( init ) {
        init( params );
    }

    const auto maybe_hooks = lua.globals()["game"]["hooks"][hook_name].get<sol::optional<sol::table>>();
    if( !maybe_hooks ) {
        return results;
    }

    const auto &hooks = *maybe_hooks;
    const auto &entries = get_hook_entries( lua, hook_name, hooks );

    auto out_idx = 1;
    auto i = size_t{ 0 };
    while( i < entries.size() ) {
        const hook_entry &e = entries[i];
        try {
            const sol::object obj = hooks.get_or<sol::object>( e.index, sol::lua_nil );
            if( obj == sol::lua_nil ) {
                ++i;
                continue;
            }

            sol::protected_function func;
            if( e.is_table ) {
                const sol::table tbl = obj.as<sol::table>();
                const sol::object hook_obj = tbl.get_or<sol::object>( "fn", sol::lua_nil );
                func = hook_obj.as<sol::protected_function>();
            } else {
                func = obj.as<sol::protected_function>();
            }

            sol::protected_function_result res = func( params );
            check_func_result( res );

            sol::object result = sol::make_object( lua, sol::lua_nil );
            if( res.valid() ) {
                result = res.get<sol::object>();
            }

            params["prev"] = result;

            sol::table one = lua.create_table();
            one["mod_id"] = e.mod_id;
            one["priority"] = e.priority;
            if( result != sol::lua_nil ) {
                one["result"] = result;
            }
            results[out_idx++] = one;

            if( result.is<bool>() && !result.as<bool>() ) {
                results["allowed"] = false;
                if( opts.exit_early ) {
                    break;
                }
            } else if( result.is<sol::table>() && opts.exit_early ) {
                results = result.as<sol::table>();
                if( !results.get_or( "allowed", true ) ) {
                    break;
                }
            }
        } catch( const std::runtime_error &e_err ) {
            debugmsg( "Failed to run hook %s[%d](%s): %s", hook_name, static_cast<int>( i ), e.mod_id.c_str(),
                      e_err.what() );
        }
        ++i;
    }

    return results;
}

auto run_dialogue_callback( const std::string &topic_id,
                            std::function < auto( sol::table &params ) -> void > init )
-> std::optional<std::string>
{
    lua_state &state = *DynamicDataLoader::get_instance().lua;
    sol::state &lua = state.lua;

    const auto maybe_funcs =
        lua.globals()["game"]["dialogue_functions"].get<sol::optional<sol::table>>();
    if( !maybe_funcs ) {
        return std::nullopt;
    }
    const sol::object callback = maybe_funcs->get<sol::object>( topic_id );
    if( !callback.is<sol::protected_function>() ) {
        return std::nullopt;
    }

    auto params = lua.create_table();
    if( init ) {
        init( params );
    }

    try {
        const sol::protected_function func = callback.as<sol::protected_function>();
        sol::protected_function_result res = func( params );
        check_func_result( res );
        if( res.get_type() == sol::type::string ) {
            return res.get<std::string>();
        }
    } catch( const std::runtime_error &e ) {
        debugmsg( "Failed to run dialogue callback for topic %s: %s", topic_id, e.what() );
    }
    return std::nullopt;
}

void reg_lua_icallback_actors( lua_state &state, Item_factory &ifactory )
{
    sol::state &lua = state.lua;

    const sol::table iuse_funcs = lua.globals()["game"]["iuse_functions"];
    const sol::table iwieldable_funcs = lua.globals()["game"]["iwieldable_functions"];
    const sol::table iwearable_funcs = lua.globals()["game"]["iwearable_functions"];
    const sol::table iequippable_funcs = lua.globals()["game"]["iequippable_functions"];
    const sol::table istate_funcs = lua.globals()["game"]["istate_functions"];
    const sol::table iconsume_funcs = lua.globals()["game"]["iconsume_functions"];
    const sol::table imelee_funcs = lua.globals()["game"]["imelee_functions"];
    const sol::table iranged_funcs = lua.globals()["game"]["iranged_functions"];
    const sol::table itrap_funcs = lua.globals()["game"]["itrap_functions"];
    const sol::table monster_funcs = lua.globals()["game"]["monster_functions"];
    const sol::table spell_funcs = lua.globals()["game"]["spell_functions"];

    const sol::table recipe_funcs = lua.globals()["game"]["recipe_functions"];

    auto it = iuse_funcs.begin();
    while( it != iuse_funcs.end() ) {
        const auto ref = *it;
        std::string key;
        try {
            key = ref.first.as<std::string>();

            switch( ref.second.get_type() ) {
                case sol::type::function: {
                    auto func = ref.second.as<sol::function>();
                    ifactory.add_actor( std::make_unique<lua_iuse_actor>(
                                            key,
                                            std::move( func ),
                                            sol::lua_nil ) );
                    break;
                }
                case sol::type::table: {
                    const auto tbl = ref.second.as<sol::table>();
                    auto use_fn = tbl.get<sol::function>( "use" );
                    auto can_use_fn = tbl.get_or<sol::function>( "can_use", sol::lua_nil );
                    ifactory.add_actor( std::make_unique<lua_iuse_actor>(
                                            key,
                                            std::move( use_fn ),
                                            std::move( can_use_fn ) ) );
                    break;
                }
                default: {
                    throw std::runtime_error( "invalid iuse object type, expected table or function" );
                }
            }
        } catch( std::runtime_error &e ) {
            debugmsg( "Failed to extract iuse_functions k='%s': %s", key, e.what() );
            break;
        }
        ++it;
    }

    // --- iwieldable registration ---
    {
        auto it = iwieldable_funcs.begin();
        while( it != iwieldable_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "iwieldable entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_wield = tbl.get_or<sol::function>( "on_wield", sol::lua_nil );
                auto on_unwield = tbl.get_or<sol::function>( "on_unwield", sol::lua_nil );
                auto can_wield = tbl.get_or<sol::function>( "can_wield", sol::lua_nil );
                auto can_unwield = tbl.get_or<sol::function>( "can_unwield", sol::lua_nil );
                ifactory.add_iwieldable_actor(
                    itype_id( key ),
                    std::make_unique<lua_iwieldable_actor>(
                        key, std::move( on_wield ), std::move( on_unwield ),
                        std::move( can_wield ), std::move( can_unwield ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract iwieldable_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- iwearable registration ---
    {
        auto it = iwearable_funcs.begin();
        while( it != iwearable_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "iwearable entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_wear = tbl.get_or<sol::function>( "on_wear", sol::lua_nil );
                auto on_takeoff = tbl.get_or<sol::function>( "on_takeoff", sol::lua_nil );
                auto can_wear = tbl.get_or<sol::function>( "can_wear", sol::lua_nil );
                auto can_takeoff = tbl.get_or<sol::function>( "can_takeoff", sol::lua_nil );
                ifactory.add_iwearable_actor(
                    itype_id( key ),
                    std::make_unique<lua_iwearable_actor>(
                        key, std::move( on_wear ), std::move( on_takeoff ),
                        std::move( can_wear ), std::move( can_takeoff ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract iwearable_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- iequippable registration ---
    {
        auto it = iequippable_funcs.begin();
        while( it != iequippable_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "iequippable entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_durability_change = tbl.get_or<sol::function>( "on_durability_change",
                                            sol::lua_nil );
                auto on_repair = tbl.get_or<sol::function>( "on_repair", sol::lua_nil );
                auto on_break = tbl.get_or<sol::function>( "on_break", sol::lua_nil );
                ifactory.add_iequippable_actor(
                    itype_id( key ),
                    std::make_unique<lua_iequippable_actor>(
                        key, std::move( on_durability_change ),
                        std::move( on_repair ), std::move( on_break ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract iequippable_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- istate registration ---
    {
        auto it = istate_funcs.begin();
        while( it != istate_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "istate entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_tick = tbl.get_or<sol::function>( "on_tick", sol::lua_nil );
                auto on_pickup = tbl.get_or<sol::function>( "on_pickup", sol::lua_nil );
                auto on_drop = tbl.get_or<sol::function>( "on_drop", sol::lua_nil );
                auto on_puff = tbl.get_or<sol::function>( "on_puff", sol::lua_nil );
                ifactory.add_istate_actor(
                    itype_id( key ),
                    std::make_unique<lua_istate_actor>(
                        key, std::move( on_tick ), std::move( on_pickup ),
                        std::move( on_drop ), std::move( on_puff ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract istate_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- iconsume registration ---
    {
        for( const auto &ref : iconsume_funcs ) {
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "iconsume entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_try_consume = tbl.get_or<sol::function>( "on_try_consume", sol::lua_nil );
                auto on_consume = tbl.get_or<sol::function>( "on_consume", sol::lua_nil );
                auto on_get_values = tbl.get_or<sol::function>( "on_get_consume_values", sol::lua_nil );
                ifactory.add_iconsume_actor(
                    itype_id( key ),
                    std::make_unique<lua_iconsume_actor>(
                        key, std::move( on_try_consume ), std::move( on_consume ),
                        std::move( on_get_values ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract iconsume_functions k='%s': %s", key, e.what() );
                break;
            }
        }
    }

    // --- imelee registration ---
    {
        auto it = imelee_funcs.begin();
        while( it != imelee_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "imelee entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_melee_attack = tbl.get_or<sol::function>( "on_melee_attack", sol::lua_nil );
                auto on_hit = tbl.get_or<sol::function>( "on_hit", sol::lua_nil );
                auto on_block = tbl.get_or<sol::function>( "on_block", sol::lua_nil );
                auto on_miss = tbl.get_or<sol::function>( "on_miss", sol::lua_nil );
                ifactory.add_imelee_actor(
                    itype_id( key ),
                    std::make_unique<lua_imelee_actor>(
                        key, std::move( on_melee_attack ), std::move( on_hit ),
                        std::move( on_block ), std::move( on_miss ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract imelee_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- iranged registration ---
    {
        auto it = iranged_funcs.begin();
        while( it != iranged_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "iranged entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_fire = tbl.get_or<sol::function>( "on_fire", sol::lua_nil );
                auto on_reload = tbl.get_or<sol::function>( "on_reload", sol::lua_nil );
                auto can_fire = tbl.get_or<sol::function>( "can_fire", sol::lua_nil );
                auto can_reload = tbl.get_or<sol::function>( "can_reload", sol::lua_nil );
                ifactory.add_iranged_actor(
                    itype_id( key ),
                    std::make_unique<lua_iranged_actor>(
                        key, std::move( on_fire ), std::move( on_reload ),
                        std::move( can_fire ), std::move( can_reload ) ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract iranged_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- bionic callback registration ---
    const sol::table bionic_funcs = lua.globals()["game"]["bionic_functions"];
    {
        auto it = bionic_funcs.begin();
        while( it != bionic_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "bionic_functions entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_activate = tbl.get_or<sol::function>( "on_activate", sol::lua_nil );
                auto on_deactivate = tbl.get_or<sol::function>( "on_deactivate", sol::lua_nil );
                auto on_installed = tbl.get_or<sol::function>( "on_installed", sol::lua_nil );
                auto on_removed = tbl.get_or<sol::function>( "on_removed", sol::lua_nil );
                bionic_callback_actors[key] = std::make_unique<lua_bionic_callback_actor>(
                                                  key, std::move( on_activate ), std::move( on_deactivate ),
                                                  std::move( on_installed ), std::move( on_removed ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract bionic_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- mutation callback registration ---
    const sol::table mutation_funcs = lua.globals()["game"]["mutation_functions"];
    {
        auto it = mutation_funcs.begin();
        while( it != mutation_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "mutation_functions entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_activate = tbl.get_or<sol::function>( "on_activate", sol::lua_nil );
                auto on_deactivate = tbl.get_or<sol::function>( "on_deactivate", sol::lua_nil );
                auto on_gain = tbl.get_or<sol::function>( "on_gain", sol::lua_nil );
                auto on_loss = tbl.get_or<sol::function>( "on_loss", sol::lua_nil );
                mutation_callback_actors[key] = std::make_unique<lua_mutation_callback_actor>(
                                                    key, std::move( on_activate ), std::move( on_deactivate ),
                                                    std::move( on_gain ), std::move( on_loss ) );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract mutation_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- itrap registration ---
    {
        auto it = itrap_funcs.begin();
        while( it != itrap_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "itrap entry must be a table" );
                }

                const auto tbl = ref.second.as<sol::table>();
                auto on_trigger_aftermath = tbl.get_or<sol::function>( "on_trigger_aftermath", sol::lua_nil );
                auto on_trigger = tbl.get_or<sol::function>( "on_trigger", sol::lua_nil );
                auto can_trigger = tbl.get_or<sol::function>( "can_trigger", sol::lua_nil );
                lua_itrap_actors[key] = std::make_unique<lua_itrap_actor>(
                                            key,
                                            std::move( can_trigger ),
                                            std::move( on_trigger ),
                                            std::move( on_trigger_aftermath )
                                        );
            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract itrap_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- monster examine callback registration ---
    {
        auto it = monster_funcs.begin();
        while( it != monster_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "monster_functions entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_tame = tbl.get_or<sol::function>( "on_tame", sol::lua_nil );
                auto get_examine_menu_entries = tbl.get_or<sol::function>( "get_examine_menu_entries",
                                                sol::lua_nil );
                auto on_examine_menu_entry = tbl.get_or<sol::function>( "on_examine_menu_entry", sol::lua_nil );
                monster_callback_actors[key] = std::make_unique<lua_monster_callback_actor>(
                                                   key, std::move( on_tame ), std::move( get_examine_menu_entries ),
                                                   std::move( on_examine_menu_entry )
                                               );

            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract monster_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- spells callback registration ---
    {
        auto it = spell_funcs.begin();
        while( it != spell_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "spell_functions entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_try_cast = tbl.get_or<sol::function>( "on_try_cast", sol::lua_nil );
                auto on_cast = tbl.get_or<sol::function>( "on_cast", sol::lua_nil );

                lua_ispell_actors[key] = std::make_unique<lua_ispell_actor>(
                                             key, std::move( on_try_cast ), std::move( on_cast ) );

            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract monster_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }

    // --- recipe / crafting callback registration ---
    {
        auto it = recipe_funcs.begin();
        while( it != recipe_funcs.end() ) {
            const auto ref = *it;
            std::string key;
            try {
                key = ref.first.as<std::string>();
                if( ref.second.get_type() != sol::type::table ) {
                    throw std::runtime_error( "recipe_functions entry must be a table" );
                }
                const auto tbl = ref.second.as<sol::table>();
                auto on_craft = tbl.get_or<sol::function>( "on_craft", sol::lua_nil );
                recipe_callback_actors[key] = std::make_unique<lua_recipe_actor>(
                                                  key, std::move( on_craft )
                                              );

            } catch( std::runtime_error &e ) {
                debugmsg( "Failed to extract recipe_functions k='%s': %s", key, e.what() );
                break;
            }
            ++it;
        }
    }
}

void resolve_extra_lua_callbacks()
{
    bionic_data::resolve_lua_callbacks( bionic_callback_actors );
    MonsterGenerator::generator().resolve_lua_monster_callbacks( monster_callback_actors );
    mutation_branch::resolve_lua_callbacks( mutation_callback_actors );
    trap::resolve_lua_callbacks( lua_itrap_actors );
    spell_type::resolve_lua_callbacks( lua_ispell_actors );
    recipe_dict.resolve_lua_callbacks( recipe_callback_actors );
}

void run_on_every_x_hooks( lua_state &state )
{
    std::vector<cata::on_every_x_hooks> &master_table =
        state.lua["game"]["cata_internal"]["on_every_x_hooks"];
    for( auto &entry : master_table ) {
        if( action_time_scale::once_every_this_tick( entry.interval ) ) {
            entry.functions.erase(
                std::remove_if(
                    entry.functions.begin(), entry.functions.end(),
            [&entry]( auto & func ) {
                try {
                    sol::protected_function_result res = func();
                    check_func_result( res );
                    // erase function only if it returns a boolean AND it's false
                    return res.get_type() == sol::type::boolean && !res.get<bool>();
                } catch( std::runtime_error &e ) {
                    debugmsg(
                        "Failed to run hook on_every_x(interval = %s): %s",
                        to_string( entry.interval ), e.what()
                    );
                }
                return false;
            }
                ),
            entry.functions.end()
            );
        }
    }
}

auto run_lua_examine( const std::string &callback_id, player &who,
                      const tripoint_bub_ms &pos ) -> void
{
    run_lua_callback( "examine_functions", callback_id, [&]( sol::table & params ) {
        params["user"] = who.as_character();
        params["pos"] = pos;
        map &here = get_map();
        const auto furn_at = here.furn( pos );
        if( furn_at != f_null ) {
            params["furniture"] = furn_at.id();
        }
        params["terrain"] = here.ter( pos ).id();
    } );
}

auto run_lua_harvest( const lua_harvest_options &opts ) -> void
{
    run_lua_callback( "harvest_functions", opts.callback_id, [&]( sol::table & params ) {
        params["user"] = opts.who.as_character();
        params["pos"] = opts.pos;
        params["seed"] = &opts.seed;
        params["from_activity"] = opts.from_activity;
    } );
}

auto run_lua_addiction_withdrawal( const std::string &callback_id, Character &who,
                                   const addiction &add ) -> void
{
    run_lua_callback( "addiction_functions", callback_id, [&]( sol::table & params ) {
        params["char"] = &who;
        params["addiction"] = add.type.str();
        params["intensity"] = add.intensity;
        params["sated"] = to_turns<int>( add.sated );
    } );
}

auto run_lua_construction_complete( const construction_id &built, Character &who,
                                    const tripoint_abs_ms &pos ) -> void
{
    const auto fill_params = [&]( sol::table & params ) -> void {
        params["char"] = &who;
        params["pos"] = cata::detail::lua_coords::to_lua( abs_to_bub( pos ) );
        params["construction"] = built.id();
    };
    run_hooks( "on_construction_complete", fill_params );

    const auto &id = built.id().str();
    auto &lua = DynamicDataLoader::get_instance().lua->lua;
    const sol::object entry = lua.globals()["game"]["construction_functions"][id];
    if( entry == sol::lua_nil ) {
        return;
    }
    try {
        if( entry.get_type() != sol::type::table ) {
            throw std::runtime_error( "construction_functions entry must be a table" );
        }
        const auto on_complete = entry.as<sol::table>().get<sol::object>( "on_complete" );
        if( on_complete == sol::lua_nil ) {
            return;
        }
        if( on_complete.get_type() != sol::type::function ) {
            throw std::runtime_error( "on_complete must be a function" );
        }
        auto params = lua.create_table();
        fill_params( params );
        sol::protected_function_result res = on_complete.as<sol::protected_function>()( params );
        check_func_result( res );
    } catch( const std::runtime_error &e ) {
        debugmsg( "Failed to run construction on_complete for '%s': %s", id, e.what() );
    }
}

auto run_lua_trigger_zone_event( const trigger_zone_event event, const std::string &zone_id,
                                 Character &who ) -> void
{
    const auto entering = event == trigger_zone_event::enter;
    const auto *const hook = entering ? "on_character_enter_trigger_zone" :
                             "on_character_exit_trigger_zone";
    const auto *const callback = entering ? "on_character_enter" : "on_character_exit";
    // A hook can remove the zone, and with it the name of its callbacks.
    const auto callback_id = trigger_zones::callback_id( zone_id );
    const auto who_id = who.getID();
    const auto fill_params = [&]( sol::table & params ) -> void {
        params["char"] = &who;
        params["zone"] = trigger_zones::handle{ .id = zone_id };
        params["pos"] = cata::detail::lua_coords::to_lua( who.bub_pos() );
    };
    if( has_hooks( hook ) ) {
        run_hooks( hook, fill_params );
        if( who.getID() != who_id || who.is_dead_state() ) {
            return;
        }
    }

    auto &lua = DynamicDataLoader::get_instance().lua->lua;
    try {
        const sol::object functions = lua.globals()["game"]["trigger_zone_functions"];
        if( functions.get_type() != sol::type::table ) {
            throw std::runtime_error( "game.trigger_zone_functions must be a table" );
        }
        const auto entry = functions.as<sol::table>().get<sol::object>( callback_id );
        if( entry == sol::lua_nil ) {
            return;
        }
        if( entry.get_type() != sol::type::table ) {
            throw std::runtime_error( "trigger_zone_functions entry must be a table" );
        }
        const auto func = entry.as<sol::table>().get<sol::object>( callback );
        if( func == sol::lua_nil ) {
            return;
        }
        if( func.get_type() != sol::type::function ) {
            throw std::runtime_error( string_format( "%s must be a function", callback ) );
        }
        auto params = lua.create_table();
        fill_params( params );
        sol::protected_function_result res = func.as<sol::protected_function>()( params );
        check_func_result( res );
    } catch( const std::runtime_error &e ) {
        debugmsg( "Failed to run %s of trigger zone '%s': %s", callback, zone_id, e.what() );
    }
}

auto get_lua_activity_on_finish( const player_activity &act ) -> std::string
{
    return get_lua_activity_prefixed_value( act, lua_activity_on_finish_prefix );
}

auto get_lua_activity_on_turn( const player_activity &act ) -> std::string
{
    return get_lua_activity_prefixed_value( act, lua_activity_on_turn_prefix );
}

auto run_lua_activity_callback( const std::string &callback_id, player &who,
                                player_activity &act ) -> void
{
    run_lua_callback( "activity_functions", callback_id, [&]( sol::table & params ) {
        params["user"] = who.as_character();
        params["activity"] = &act;
        params["name"] = act.name;
        if( auto *state = get_active_lua_state() ) {
            params["data"] = make_lua_activity_data_table( state->lua, act );
        }
        if( !act.coords.empty() ) {
            params["pos"] = act.coords.front();
        }
    } );
}

} // namespace cata

namespace cata
{

int get_lua_api_version()
{
    return LUA_API_VERSION;
}

void lua_state_deleter::operator()( lua_state *state ) const
{
    cata::lua_action_menu::clear_entries();
    bionic_callback_actors.clear();
    mutation_callback_actors.clear();
    lua_itrap_actors.clear();
    monster_callback_actors.clear();
    lua_ispell_actors.clear();
    recipe_callback_actors.clear();
    get_hook_cache().clear();
    delete state;
}

void run_on_game_save_hooks( lua_state &state )
{
    run_hooks( "on_game_save", nullptr, { .state = &state } );
}

void run_on_game_load_hooks( lua_state &state )
{
    run_hooks( "on_game_load", nullptr, { .state = &state } );
}

void run_on_mapgen_postprocess_hooks( lua_state &state, mapgen_constructor &m,
                                      const tripoint_abs_omt &p, const time_point &when )
{
    run_hooks( "on_mapgen_postprocess", [&]( sol::table & params ) {
        params["map"] = &m;
        params["omt"] = cata::detail::lua_coords::to_lua( p );
        params["when"] = when;
    }, { .state = &state } );
}

void run_on_mapgen_postprocess_hooks_batch( lua_state &state, mapgen_constructor &constructor,
        std::span<const mapgen_hook_batch_item> items )
{
    if( items.empty() ) {
        return;
    }

    auto &lua = state.lua;
    const auto maybe_hooks = lua.globals()["game"]["hooks"]["on_mapgen_postprocess"]
                             .get<sol::optional<sol::table>>();
    if( !maybe_hooks ) {
        return;
    }

    const auto &hooks   = *maybe_hooks;
    const auto &entries = get_hook_entries( lua, "on_mapgen_postprocess", hooks );
    if( entries.empty() ) {
        return;
    }

    // Create the params table once for the whole batch.
    // params["map"] holds a pointer to constructor; bind_existing_submaps() rebinds the
    // underlying submap target in-place, so the Lua side always sees current data
    // without us needing to reassign params["map"] per item.
    // The results table is intentionally omitted — on_mapgen_postprocess callers
    // discard the return value, so tracking per-hook results is pure overhead.
    auto params = lua.create_table();
    params["map"] = &constructor;

    std::ranges::for_each( items, [&]( const mapgen_hook_batch_item & item ) {
        const auto scope = rng_scope( item.seed );
        constructor.bind_omt_for_hook( item.omt_pos );
        params["prev"] = sol::lua_nil;
        params["omt"]  = cata::detail::lua_coords::to_lua( item.omt_pos );
        params["when"] = item.when;

        std::ranges::for_each( entries, [&]( const hook_entry & e ) {
            try {
                const sol::object obj = hooks.get_or<sol::object>( e.index, sol::lua_nil );
                if( obj == sol::lua_nil ) {
                    return;
                }

                sol::protected_function func;
                if( e.is_table ) {
                    func = obj.as<sol::table>()
                           .get_or<sol::object>( "fn", sol::lua_nil )
                           .as<sol::protected_function>();
                } else {
                    func = obj.as<sol::protected_function>();
                }

                sol::protected_function_result res = func( params );
                check_func_result( res );

                if( res.valid() ) {
                    params["prev"] = res.get<sol::object>();
                }
            } catch( const std::runtime_error &err ) {
                debugmsg( "Failed to run hook on_mapgen_postprocess[%d]: %s",
                          e.index, err.what() );
            }
        } );
    } );
}

bool has_mapgen_postprocess_hooks( lua_state &state )
{
    const auto maybe_hooks = state.lua.globals()["game"]["hooks"]["on_mapgen_postprocess"]
                             .get<sol::optional<sol::table>>();
    return maybe_hooks.has_value() && !maybe_hooks->empty();
}

} // namespace cata
