#include "init.h"

#include "activity_type.h"
#include "addiction.h"
#include "item/ammo.h"
#include "anatomy.h"
#include "artifact.h"
#include "behavior/behavior.h"
#include "bionics.h"
#include "game/bodypart.h"
#include "cata_utility.h"
#include "catalua.h"
#include "catalua/catalua_impl.h"
#include "clzones.h"
#include "construction.h"
#include "crafting_gui.h"
#include "creature.h"
#include "cursesdef.h"
#include "debug.h"
#include "utils/dependency_tree.h"
#include "dialogue.h"
#include "enchantments/enchantment_condition.h"
#include "faction.h"
#include "item/fault.h"
#include "filesystem.h"
#include "flag.h"
#include "fstream_utils.h"
#include "item/harvest.h"
#include "item/item_action.h"
#include "item_factory.h"
#include "json.h"
#include "language.h"
#include "loading_ui.h"
#include "catalua/lua_sidebar_widgets.h"
#include "map/emit.h"
#include "map/map_feature_descriptions.h"
#include "map/mapbuffer.h"
#include "map/mapdata.h"
#include "mapgen/map_extras.h"
#include "mapgen/mapgen.h"
#include "mapgen/mapgen_async.h"
#include "mapgen/mapgen_color_palette.h"
#include "martialarts.h"
#include "utils/generic_factory.h"
#include "utils/json_dom.h"
#include "utils/json_files.h"
#include "game/mission.h"
#include "mod_manager.h"
#include "game/monfaction.h"
#include "mongroup.h"
#include "monstergenerator.h"
#include "mutation.h"
#include "mutation_data.h"
#include "npc.h"
#include "npc_class.h"
#include "options.h"
#include "sdl/overlay_ordering.h"
#include "overmap/omdata.h"
#include "overmap/overmap.h"
#include "overmap/overmap_special.h"
#include "overmap/overmapbuffer.h"
#include "panels.h"
#include "profession.h"
#include "craft/recipe_dictionary.h"
#include "regional_settings.h"
#include "requirements.h"
#include "rng.h"
#include "sdl/rotatable_symbols.h"
#include "scenario.h"
#include "sdltiles.h"
#include "skill.h"
#include "sounds.h"
#include "speech.h"
#include "start_location.h"
#include "utils/string_formatter.h"
#include "text_snippets.h"
#include "thread_pool.h"
#include "translations.h"
#include "trap.h"
#include "type_id.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle_group.h"
#include "vehicle/vehicle_palette.h"
#include "weather/weather.h"
#include "worldfactory.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <exception>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <ranges>
#include <set>
#include <sstream> // for throwing errors
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(TILES)
#  include "mod_tileset.h"
#  include "tileset_loading.h"
#endif

namespace
{

/// Parsed documents of the data files read since the last finalization, by path. Finalization
/// reads deferred objects and mapgen definitions again from them.
struct loaded_json_doms {
    std::mutex mutex;
    std::unordered_map<std::string, std::shared_ptr<const json_dom_doc>> docs;
};

auto json_dom_registry() -> loaded_json_doms & // *NOPAD*
{
    static auto files = loaded_json_doms{};
    return files;
}

auto register_json_dom( const std::string &path, std::shared_ptr<const json_dom_doc> doc ) -> void
{
    const auto lock = std::scoped_lock( json_dom_registry().mutex );
    json_dom_registry().docs.insert_or_assign( path, std::move( doc ) );
}

auto clear_json_dom_registry() -> void
{
    const auto lock = std::scoped_lock( json_dom_registry().mutex );
    json_dom_registry().docs.clear();
}

/// The JSON files of a content pack or of its mod interactions, in load order.
auto data_files_of( const std::string &path,
                    const bool mod_interactions ) -> std::vector<std::string>
{
    // get a list of all files in the directory
    auto files = std::vector<std::string> {};
    if( mod_interactions ) {
        const auto general_mod_interact_path = path + "/mod_interactions";
        if( dir_exist( general_mod_interact_path ) ) {
            auto &mods = world_generator->active_world->info->active_mod_order;
            for( mod_id mod_info_id : mods ) {
                const auto mod_interact_path = general_mod_interact_path + "/" + mod_info_id.str();
                if( dir_exist( mod_interact_path ) ) {
                    std::ranges::copy( get_json_files( mod_interact_path ), std::back_inserter( files ) );
                }
            }
        }
        if( files.empty() ) {
            return files;
        }
    } else {
        files = get_files_from_path_exclude( ".json", "mod_interactions", path, true )
                | std::views::filter( is_json_file ) | std::ranges::to<std::vector>();
    }

    if( files.empty() ) {
        const auto tmp = std::ifstream( path.c_str(), std::ios::in );
        if( tmp ) {
            // path is actually a file, don't checking the extension,
            // assume we want to load this file anyway
            files.push_back( path );
        }
    }
    return files;
}

/// A data file being read and parsed with yyjson on a pool worker.
using json_dom_task = std::shared_ptr<claimable_task<std::shared_ptr<const json_dom_doc>>>;

/// Data files being read and parsed with yyjson on pool workers ahead of the main thread, by path.
/// Each file is a pool task of its own, queued in load order. The main thread takes each file by
/// path, and parses a file that no worker has started itself, so it never waits behind queued
/// files. Main thread only.
auto json_dom_prefetch() -> std::unordered_map<std::string, json_dom_task> & // *NOPAD*
{
    static auto files = std::unordered_map<std::string, json_dom_task> {};
    return files;
}

/// Starts parsing the data files of `packs` on the thread pool, for take_json_dom_file.
auto start_json_dom_prefetch( const std::vector<mod_id> &packs ) -> void
{
    auto &pool = get_thread_pool();
    // Without workers, the main thread parses each file anyway. Skip listing the files twice.
    if( pool.num_workers() == 0 ) {
        return;
    }
    for( const auto mod_interactions : { false, true } ) {
        for( const mod_id &mod : packs ) {
            for( const auto &path : data_files_of( mod->path, mod_interactions ) ) {
                json_dom_prefetch().try_emplace( path, pool.submit_claimable( [path]() {
                    return parse_json_dom( read_entire_file( path ) );
                } ) );
            }
        }
    }
}

/// The data file at `path` parsed, by a pool worker or now.
auto take_json_dom_file( const std::string &path ) -> std::shared_ptr<const json_dom_doc>
{
    if( auto file = json_dom_prefetch().extract( path ) ) {
        return file.mapped()->take();
    }
    return parse_json_dom( read_entire_file( path ) );
}

} // namespace

auto find_json_dom( const std::string &path ) -> std::shared_ptr<const json_dom_doc>
{
    {
        const auto lock = std::scoped_lock( json_dom_registry().mutex );
        const auto &docs = json_dom_registry().docs;
        if( const auto found = docs.find( path ); found != docs.end() ) {
            return found->second;
        }
    }
    return parse_json_dom( read_entire_file( path ) );
}

DynamicDataLoader::DynamicDataLoader()
{
    initialize();
}

DynamicDataLoader::~DynamicDataLoader() = default;

DynamicDataLoader &DynamicDataLoader::get_instance()
{
    static DynamicDataLoader theDynamicDataLoader;
    return theDynamicDataLoader;
}

void DynamicDataLoader::load_object( const JsonObject &jo, const std::string &src,
                                     const std::string &base_path,
                                     const std::string &full_path )
{
    const std::string type = jo.get_string( "type" );
    const t_type_function_map::iterator it = type_function_map.find( type );
    if( it == type_function_map.end() ) {
        jo.throw_error( "unrecognized JSON object", "type" );
    }
    it->second( jo, src, base_path, full_path );
}

void DynamicDataLoader::load_deferred( deferred_json &data )
{
    while( !data.empty() ) {
        const size_t n = data.size();
        for( size_t idx = 0; idx != n; ++idx ) {
            auto it = data.begin();
            std::advance( it, idx );
            if( !it->first.path ) {
                debugmsg( "JSON source location has null path, data may load incorrectly" );
            } else {
                try {
                    auto jsin = JsonIn( find_json_dom( *it->first.path ), it->first );
                    JsonObject jo = jsin.get_object();
                    load_object( jo, it->second );
                } catch( const JsonError &err ) {
                    debugmsg( "(json-error)\n%s", err.what() );
                }
            }
            inp_mngr.pump_events();
        }
        auto it = data.begin();
        std::advance( it, n );
        data.erase( data.begin(), it );
        if( data.size() == n ) {
            for( const auto &elem : data ) {
                if( !elem.first.path ) {
                    debugmsg( "JSON source location has null path when reporting circular/missing dependency" );
                } else {
                    try {
                        throw_error_at_json_loc( elem.first,
                                                 "JSON contains circular/missing dependency, this object is discarded" );
                    } catch( const JsonError &err ) {
                        debugmsg( "(json-error)\n%s", err.what() );
                    }
                }
                inp_mngr.pump_events();
            }
            data.clear();
            return; // made no progress on this cycle so abort
        }
    }
}

static void load_ignored_type( const JsonObject &jo )
{
    // This does nothing!
    // This function is used for types that are to be ignored
    // (for example for testing or for unimplemented types)
    jo.allow_omitted_members();
}

void DynamicDataLoader::add( const std::string &type,
                             std::function<void( const JsonObject &, const std::string &, const std::string &, const std::string & )>
                             f )
{
    const auto pair = type_function_map.emplace( type, f );

    if( !pair.second ) {
        throw std::runtime_error( string_format( "tried to insert a second handler for %s", type ) );
    }
}

void DynamicDataLoader::add( const std::string &type,
                             const std::function<void( const JsonObject &, const std::string & )> &f )
{
    const auto pair = type_function_map.emplace( type, [f]( const JsonObject & obj,
                      const std::string & src,
    const std::string &, const std::string & ) {
        f( obj, src );
    } );
    if( !pair.second ) {
        throw std::runtime_error( string_format( "tried to insert a second handler for %s", type ) );
    }
}

void DynamicDataLoader::add( const std::string &type,
                             const std::function<void( const JsonObject & )> &f )
{
    const auto pair = type_function_map.emplace( type, [f]( const JsonObject & obj, const std::string &,
    const std::string &, const std::string & ) {
        f( obj );
    } );
    if( !pair.second ) {
        throw std::runtime_error( string_format( "tried to insert a second handler for %s", type ) );
    }
}

void DynamicDataLoader::initialize()
{
    // all of the applicable types that can be loaded, along with their loading functions
    // Add to this as needed with new StaticFunctionAccessors or new ClassFunctionAccessors for new applicable types
    // Static Function Access
    add( "WORLD_OPTION", &load_world_option );
    add( "EXTERNAL_OPTION", &load_external_option );
    add( "OPTION", &load_ignored_type );
    add( "OPTION_GROUP", &load_ignored_type );
    add( "OPTION_SPACE", &load_ignored_type );
    add( "fault", &fault::load_fault );
    add( "emit", &emit::load_emit );
    add( "activity_type", &activity_type::load );
    add( "profession_item_substitutions", &profession::load_item_substitutions );
    add( "skill", &Skill::load_skill );
    add( "skill_display_type", &SkillDisplayType::load );
    add( "dream", &dreams::load );
    add( "mutation_category", &mutation_category_trait::load );
    add( "mutation_type", &load_mutation_type );
    add( "MONSTER_BLACKLIST", &MonsterGroupManager::LoadMonsterBlacklist );
    add( "MONSTER_WHITELIST", &MonsterGroupManager::LoadMonsterWhitelist );
    add( "speech", &load_speech );
    add( "ammunition_type", &ammunition_type::load_ammunition_type );
    add( "SCENARIO_BLACKLIST", &scen_blacklist::load_scen_blacklist );
    add( "hit_range", &Creature::load_hit_range );

    // json/colors.json would be listed here, but it's loaded before the others (see init_colors())
    // Non Static Function Access
    add( "snippet", []( const JsonObject & jo ) {
        SNIPPET.load_snippet( jo );
    } );
    add( "item_group", []( const JsonObject & jo ) {
        item_controller->load_item_group( jo );
    } );
    add( "trait_group", []( const JsonObject & jo ) {
        mutation_branch::load_trait_group( jo );
    } );
    add( "item_action", []( const JsonObject & jo ) {
        item_action_generator::generator().load_item_action( jo );
    } );

    add( "vehicle",  &vehicle_prototype::load );
    add( "vehicle_group",  &VehicleGroup::load );
    add( "vehicle_placement",  &VehiclePlacement::load );
    add( "vehicle_spawn",  &VehicleSpawn::load );

    add( "requirement", []( const JsonObject & jo ) {
        requirement_data::load_requirement( jo );
    } );

    add( "AMMO", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_ammo( jo, src );
    } );
    add( "GUN", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_gun( jo, src );
    } );
    add( "ARMOR", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_armor( jo, src );
    } );
    add( "PET_ARMOR", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_pet_armor( jo, src );
    } );
    add( "TOOL", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_tool( jo, src );
    } );
    add( "TOOLMOD", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_toolmod( jo, src );
    } );
    add( "TOOL_ARMOR", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_tool_armor( jo, src );
    } );
    add( "BOOK", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_book( jo, src );
    } );
    add( "COMESTIBLE", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_comestible( jo, src );
    } );
    add( "CONTAINER", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_container( jo, src );
    } );
    add( "ENGINE", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_engine( jo, src );
    } );
    add( "WHEEL", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_wheel( jo, src );
    } );
    add( "FUEL", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_fuel( jo, src );
    } );
    add( "GUNMOD", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_gunmod( jo, src );
    } );
    add( "MAGAZINE", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_magazine( jo, src );
    } );
    add( "BATTERY", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_battery( jo, src );
    } );
    add( "GENERIC", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_generic( jo, src );
    } );
    add( "BIONIC_ITEM", []( const JsonObject & jo, const std::string & src ) {
        item_controller->load_bionic( jo, src );
    } );

    add( "MIGRATION", []( const JsonObject & jo ) {
        item_controller->load_migration( jo );
    } );

    add( "charge_removal_blacklist", charge_removal_blacklist::load );
    add( "to_cbc_migration", to_cbc_migration::load );

    add( "monster_adjustment", &load_monster_adjustment );
    add( "recipe_category", &load_recipe_category );
    add( "recipe",  &recipe_dictionary::load_recipe );
    add( "uncraft", &recipe_dictionary::load_uncraft );
    add( "nested_category", &recipe_dictionary::load_nested_category );
    add( "oter_id_migration", &overmap::load_oter_id_migration );
    add( "mapgen", &load_mapgen );
    add( "city_building", &city_buildings::load );
    add( "map_feature_description", &map_feature_descriptions::load_map_feature_descriptions );

    add( "region_settings", &load_region_settings );
    add( "region_overlay", &load_region_overlay );
    add( "ITEM_BLACKLIST", []( const JsonObject & jo ) {
        item_controller->load_item_blacklist( jo );
    } );
    add( "TRAIT_BLACKLIST", []( const JsonObject & jo ) {
        mutation_branch::load_trait_blacklist( jo );
    } );

    // loaded earlier.
    add( "colordef", &load_ignored_type );
    // mod information, ignored, handled by the mod manager
    add( "MOD_INFO", &load_ignored_type );

    add( "faction", &faction_template::load );
    add( "npc", &npc_template::load );
    add( "talk_topic", &load_talk_topic );

    add( "MONSTER_FACTION", &monfactions::load_monster_faction );

    add( "sound_effect", &sfx::load_sound_effects );
    add( "sound_effect_preload", &sfx::load_sound_effect_preload );
    add( "playlist", &sfx::load_playlist );

    add( "overlay_order", &load_overlay_ordering );
    add( "harvest", []( const JsonObject & jo, const std::string & src ) {
        harvest_list::load( jo, src );
    } );

    add( "monster_attack", []( const JsonObject & jo, const std::string & src ) {
        MonsterGenerator::generator().load_monster_attack( jo, src );
    } );
    add( "palette", mapgen_palette::load );
    add( "rotatable_symbol", &rotatable_symbols::load );
    add( "named_color", &RGBColor::load_named_color );
    add( "vehicle_blacklist", &vehicle_prototype::load_vehicle_blacklist );
#if defined(TILES)
    add( "mod_tileset", &load_mod_tileset );
#else
    // No TILES - no tilesets
    add( "mod_tileset", &load_ignored_type );
#endif
    for( const auto &[json_type, func] : generic_factory_base::get_all_loaders() ) {
        add( json_type, func );
    }
}

void DynamicDataLoader::load_data_from_path( const std::string &path, const std::string &src,
        loading_ui &ui, const bool mod_interactions )
{
    assert( !finalized && "Can't load additional data after finalization.  Must be unloaded first." );
    // We assume that each folder is consistent in itself,
    // and all the previously loaded folders.
    // E.g. the core might provide a vpart "frame-x"
    // the first loaded mode might provide a vehicle that uses that frame
    // But not the other way round.

    // iterate over each file
    for( const auto &file : data_files_of( path, mod_interactions ) ) {
        auto doc = take_json_dom_file( file );
        register_json_dom( file, doc );
        try {
            // parse it
            auto jsin = JsonIn( std::move( doc ), file );
            load_all_from_json( jsin, src, ui, path, file );
        } catch( const JsonError &err ) {
            throw std::runtime_error( err.what() );
        }
    }
}

void DynamicDataLoader::load_all_from_json( JsonIn &jsin, const std::string &src, loading_ui &,
        const std::string &base_path, const std::string &full_path )
{
    // TEMPORARY until 0.G: Remove single object support for consistency
    if( jsin.test_object() ) {
        // find type and dispatch single object
        JsonObject jo = jsin.get_object();
        load_object( jo, src, base_path, full_path );
        jo.finish();
    } else if( jsin.test_array() ) {
        jsin.start_array();
        // find type and dispatch each object until array close
        while( !jsin.end_array() ) {
            JsonObject jo = jsin.get_object();
            load_object( jo, src, base_path, full_path );
            jo.finish();
        }
    } else {
        // not an object or an array?
        jsin.error( "expected object or array" );
    }
    inp_mngr.pump_events();
}

void DynamicDataLoader::unload_data()
{
    finalized = false;
    clear_json_dom_registry();
    get_options().external_overrides.clear();

    //Moved to the top as a temp hack until vehicles are made into game objects
    vehicle_prototype::reset();
    cleanup_arenas();

    generic_factory_base::reset_all();
    activity_type::reset();
    ammunition_type::reset();
    behavior::reset();
    bionic_data::reset();
    charge_removal_blacklist::reset();
    Creature::reset_hit_range();
    dreams::clear();
    emit::reset();
    enchantment_condition::reset();
    faction_template::reset();
    fault::reset();
    harvest_list::reset();
    item_action_generator::generator().reset();
    item_controller->reset();
    MapExtras::reset();
    map_feature_descriptions::reset_map_feature_descriptions();
    mapgen_palette::reset();
    mission_type::reset();
    monfactions::reset();
    MonsterGenerator::generator().reset();
    MonsterGroup::reset();
    mutation_branch::reset_all();
    mutation_category_trait::reset();
    mutations_category.clear();
    npc_template::reset();
    overmap_terrains::reset();
    overmap::reset_oter_id_migrations();
    profession::reset();
    recipe_dictionary::reset();
    requirement_data::reset();
    reset_furn_ter();
    reset_mapgens();
    reset_monster_adjustment();
    reset_mutation_types();
    reset_overlay_ordering();
    reset_recipe_categories();
    reset_region_settings();
    reset_scenarios_blacklist();
    reset_speech();
    rotatable_symbols::reset();
    Skill::reset();
    SkillDisplayType::reset();
    SNIPPET.clear_snippets();
    to_cbc_migration::reset();
    trap::reset();
    unload_talk_topics();
    VehicleGroup::reset();
    VehiclePlacement::reset();
    VehicleSpawn::reset();
    l10n_data::unload_mod_catalogues();
    RGBColor::unload_names();
#if defined(TILES)
    reset_mod_tileset();
#endif

    // Has to be cleaned last in case one of the above data collections
    // holds references to Lua functions or tables.
    cata::lua_sidebar_widgets::clear_widgets();
    lua.reset();
}

void DynamicDataLoader::finalize_loaded_data( loading_ui &ui )
{
    assert( !finalized && "Can't finalize the data twice." );
    const auto clear_docs = on_out_of_scope( &clear_json_dom_registry );

    ui.new_context( _( "Finalizing" ) );

    struct finalize_entry {
        std::string name;
        /// Runs on the main thread.
        std::function < auto() -> void > run = nullptr;
        /// Runs on a pool worker after `run`. Until the join, it must not write data that the main
        /// thread steps or the other pool tasks (mapgen setup) use, and must not read data that
        /// they write. Its exception is thrown at the join.
        std::function < auto() -> void > on_worker = nullptr;
        /// Wait for the worker steps before this step.
        bool after_workers = false;
    };
    const auto entries = std::vector<finalize_entry> {{
            { _( "Emissions" ), &emit::finalize },
            {
                _( "Items" ), []()
                {
                    item_controller->finalize();
                }
            },
            {
                _( "Crafting requirements" ), []()
                {
                    requirement_data::finalize();
                }
            },
            { _( "Vehicle Groupss" ), &VehicleGroup::finalize },
            { _( "Field types" ), &field_types::finalize_all },
            { _( "Traps" ), &trap::finalize_all },
            { _( "Terrain" ), &set_ter_ids },
            { _( "Furniture" ), &finalize_furn },
            { _( "Overmap terrain" ), &overmap_terrains::finalize },
            { _( "Zone manager" ), &zone_manager::reset_manager },
            { .name = _( "Vehicle prototypes" ), .on_worker = &vehicle_prototype::finalize },
            {
                // Recipes need the final items, requirements and overmap terrain.
                // An exception to the rule of on_worker: Item_factory::find_template reads the
                // recipe dictionary for an item id that names no item but an overmap terrain. Only
                // bad data has such ids. The vehicle step or mapgen setup can then read the recipe
                // dictionary while this step writes it.
                .name = _( "Crafting recipes" ), .run = &recipe_dictionary::load_deferred,
                .on_worker = &recipe_dictionary::finalize
            },
            {
                _( "Mapgen weights" ), []()
                {
#if defined(TILES)
                    // Loading the tileset needs this thread, but none of the game data that
                    // the worker threads are busy with, so it fills the wait for them.
                    calculate_mapgen_weights( &tileset_loading::load_for_active_world );
#else
                    calculate_mapgen_weights();
#endif
                }
            },
            { _( "Monster groups" ), &MonsterGroup::finalize_all },
            { _( "Monster factions" ), &monfactions::finalize },
            { _( "Factions" ), &npc_factions::finalize },
            { _( "Missions" ), &mission_type::finalize_all },
            { _( "Behaviors" ), &behavior::finalize },
            { _( "Harvest lists" ), &harvest_list::finalize_all },
            { _( "Mutations" ), &mutation_branch::finalize_all },
            {
                // Wait for the worker steps: they read the translation library, and loading the
                // mod catalogues replaces it.
                .name = _( "Localization" ), .run = &l10n_data::load_mod_catalogues,
                .after_workers = true
            },
#if defined(TILES)
            { _( "Tileset" ), &load_tileset },
#endif
        }
    };

    for( const finalize_entry &e : entries ) {
        ui.add_entry( e.name );
    }
    for( const auto &[name, func] : generic_factory_base::get_all_finalizers() ) {
        ui.add_entry( name );
    }

    auto on_workers = std::vector<std::future<void>> {};
    // Wait for the worker steps also after an exception, because the game data that they use
    // is unloaded then.
    const auto wait_for_workers = on_out_of_scope( [&on_workers]() {
        for( auto &done : on_workers ) {
            if( done.valid() ) {
                done.wait();
            }
        }
    } );
    ui.show();
    for( const finalize_entry &e : entries ) {
        if( e.after_workers ) {
            for( auto &done : on_workers ) {
                done.get();
            }
            drain_worker_thread_debugmsgs();
        }
        if( e.run ) {
            e.run();
        }
        if( e.on_worker ) {
            // Draw one seed from the main engine for each step, and seed the engine of the thread
            // that runs the step with it until the step ends. Then the draws of these steps do not
            // depend on the number of workers or on scheduling.
            const auto seed = rng_get_engine()();
            on_workers.emplace_back( get_thread_pool().submit_returning( [&e, seed]() {
                const auto restore_rng = restore_on_out_of_scope( rng_get_engine() );
                rng_get_engine().seed( seed );
                e.on_worker();
            } ) );
        }
        ui.proceed();
    }
    for( const auto &[name, func] : generic_factory_base::get_all_finalizers() ) {
        func();
        ui.proceed();
    }
    // Make sure every generic factory is finalized
    generic_factory_base::assert_all_finalized();
}

void DynamicDataLoader::load_all_deferred( loading_ui &ui )
{
    assert( !finalized && "Can't finalize the data twice." );
    ui.new_context( _( "Loading Deferred" ) );

    for( const auto &[name, func] : generic_factory_base::get_all_deferred_loaders() ) {
        ui.add_entry( name );
    }

    ui.show();

    for( const auto &[name, func] : generic_factory_base::get_all_deferred_loaders() ) {
        func();
        ui.proceed();
    }
}

void DynamicDataLoader::check_consistency( loading_ui &ui )
{
    ui.new_context( _( "Verifying" ) );

    using named_entry = std::pair<std::string, std::function<void()>>;
    const std::vector<named_entry> entries = {{
            {
                _( "Crafting requirements" ), []()
                {
                    requirement_data::check_consistency();
                }
            },
            { _( "Emissions" ), &emit::check_consistency },
            { _( "Activities" ), &activity_type::check_consistency },
            {
                _( "Items" ), []()
                {
                    item_controller->check_definitions();
                }
            },
            { _( "Engine faults" ), &fault::check_consistency },
            { _( "Vehicle groups" ), &VehicleGroup::check },
            { _( "Vehicle prototypes" ), &vehicle_prototype::check_item_spawns },
            { _( "Mapgen definitions" ), &check_mapgen_definitions },
            { _( "Mapgen palettes" ), &mapgen_palette::check_definitions },
            {
                _( "Monster types" ), []()
                {
                    MonsterGenerator::generator().check_monster_definitions();
                }
            },
            { _( "Monster groups" ), &MonsterGroup::check_consistency },
            { _( "Professions" ), &profession::check_definitions },
            { _( "Scenarios" ), &scenario::check_definitions },
            { _( "Mutations" ), &mutation_branch::check_consistency },
            { _( "Mutation Categories" ), &mutation_category_trait::check_consistency },
            { _( "Overmap terrain" ), &overmap_terrains::check_consistency },
            { _( "Regional settings" ), &check_regional_settings },
            { _( "Ammunition types" ), &ammunition_type::check_consistency },
            { _( "NPC classes" ), &npc_class::check_consistency },
            {
                _( "Item actions" ), []()
                {
                    item_action_generator::generator().check_consistency();
                }
            },
            { _( "Harvest lists" ), &harvest_list::check_consistency },
            { _( "NPC templates" ), &npc_template::check_consistency },
            { _( "Body parts" ), &body_part_type::check_consistency },
            { _( "Anatomies" ), &anatomy::check_consistency },
            { _( "Factions" ), &faction_template::check_consistency },
        }
    };

    for( const named_entry &e : entries ) {
        ui.add_entry( e.first );
    }

    for( const auto &[name, func] : generic_factory_base::get_all_checkers() ) {
        ui.add_entry( name );
    }

    ui.show();
    for( const named_entry &e : entries ) {
        e.second();
        ui.proceed();
    }
    for( const auto &[name, func] : generic_factory_base::get_all_checkers() ) {
        func();
        ui.proceed();
    }

    finalized = true;
}

/**
 * Load & finalize specified content packs.
 * @param ui structure for load progress display
 * @param msg string to display whilst loading prompt
 * @param packs content packs to load in correct dependent order
 */
static void load_and_finalize_packs( loading_ui &ui, const std::string &msg,
                                     const std::vector<mod_id> &packs )
{
    ui.new_context( msg );
    std::vector<mod_id> missing;
    std::vector<mod_id> available;

    for( const mod_id &e : packs ) {
        if( e.is_valid() ) {
            available.emplace_back( e );
            ui.add_entry( e->name() );
        } else {
            missing.push_back( e );
        }
    }

    for( const mod_id &e : missing ) {
        debugmsg( "unknown content pack [%s]", e );
    }

    DynamicDataLoader &loader = DynamicDataLoader::get_instance();

    const auto stop_ahead_loads = on_out_of_scope( []() {
        // Stop the prefetch first: the base phase of the tileset can wait in the pool behind it.
        // The queued task of a file that no worker started skips the file, and a parse in
        // progress finishes.
        json_dom_prefetch().clear();
#if defined(TILES)
        tileset_loading::discard_ahead();
#endif
    } );
    start_json_dom_prefetch( available );
#if defined(TILES)
    // Loading the tileset comes last. Queue its base phase, which needs no game data and no main
    // thread renderer calls, on the thread pool now, behind the prefetch tasks.
    tileset_loading::start_ahead();
#endif

    cata::lua_sidebar_widgets::clear_widgets();
    loader.lua = cata::make_wrapped_state();

    cata::init_global_state_tables( *loader.lua, available );

    ui.show();
    for( const mod_id &mod : available ) {
        if( mod->lua_api_version ) {
            if( cata::get_lua_api_version() != *mod->lua_api_version ) {
                // The mod may be broken, but let's be user-friendly and try to load it anyway
                debugmsg(
                    "Content pack uses outdated Lua API (current: %d, uses: %d) %s [%s]",
                    cata::get_lua_api_version(), *mod->lua_api_version,
                    mod->name(), mod
                );
            }
            cata::set_mod_being_loaded( *loader.lua, mod );
            cata::run_mod_preload_script( *loader.lua, mod );
        }
    }

    cata::reg_lua_icallback_actors( *loader.lua, *item_controller );

    for( const mod_id &mod : available ) {
        loader.load_data_from_path( mod->path, mod.str(), ui, false );
        ui.proceed();
    }
    ui.new_context( msg );
    for( const mod_id &e : available ) {
        ui.add_entry( e->name() );
    }
    ui.show();
    for( const mod_id &mod : available ) {
        loader.load_data_from_path( mod->path, mod.str(), ui, true );
        ui.proceed();
    }

    loader.load_all_deferred( ui );
    loader.finalize_loaded_data( ui );

    cata::resolve_extra_lua_callbacks();

    for( const mod_id &mod : available ) {
        if( mod->lua_api_version ) {
            cata::set_mod_being_loaded( *loader.lua, mod );
            cata::run_mod_finalize_script( *loader.lua, mod );
        }
    }

    loader.check_consistency( ui );

    init::load_main_lua_scripts( *loader.lua, packs );
    cata::clear_mod_being_loaded( *loader.lua );
    // Update cached hook-presence flag so worker threads know whether to queue
    // deferred mapgen postprocess hooks (avoids lock + allocation overhead per omt
    // when no on_mapgen_postprocess hooks are registered).
    refresh_mapgen_postprocess_hook_presence( *loader.lua );
}

auto init::load_main_lua_scripts( cata::lua_state &state, const std::vector<mod_id> &packs ) -> int
{
    state.lua.script( R"(
        for k, v in pairs(package.loaded)
            do package.loaded[k] = nil
        end
    )" );
    auto range = packs | std::views::filter( []( const mod_id & mod ) { return mod.is_valid() && mod->lua_api_version; } );
    for( const auto &mod : range ) {
        cata::set_mod_being_loaded( state, mod );
        cata::run_mod_main_script( state, mod );
    }
    const auto loaded = std::ranges::distance( range );
    panel_manager::get_manager().sync_lua_panels();
    return loaded;
}

bool init::is_data_loaded()
{
    return DynamicDataLoader::get_instance().is_data_finalized();
}

static void clear_loaded_data()
{
    DynamicDataLoader::get_instance().unload_data();
}

static auto normalize_mod_load_order( std::vector<mod_id> mods ) -> std::vector<mod_id>
{
    auto found = std::set<mod_id> {};
    mods.erase( std::remove_if( mods.begin(), mods.end(), [&found]( const auto & e ) {
        if( found.contains( e ) ) {
            return true;
        }
        found.insert( e );
        return false;
    } ), mods.end() );

    const auto core_iter = std::ranges::find_if( mods, []( const auto & e ) { return e->core; } );
    if( core_iter != mods.end() ) {
        const auto core_pack = *core_iter;
        mods.erase( core_iter );
        mods.insert( mods.begin(), core_pack );
    } else {
        mods.insert( mods.begin(), mod_management::get_default_core_content_pack() );
    }

    return mods;
}

void init::load_core_bn_modfiles()
{
    clear_loaded_data();

    loading_ui ui( false );
    load_and_finalize_packs(
        ui, _( "Loading content packs" ),
    { mod_management::get_default_core_content_pack() }
    );
}

void init::load_world_modfiles( loading_ui &ui, const world *world,
                                const std::string &artifacts_file )
{
    clear_loaded_data();

    auto &mods = world->info->active_mod_order;
    mods = normalize_mod_load_order( mods );

    // TODO: get rid of artifacts
    load_artifacts( world, artifacts_file );

    // this code does not care about mod dependencies,
    // it assumes that those dependencies are static and
    // are resolved during the creation of the world.
    // That means world->active_mod_order contains a list
    // of mods in the correct order.
    load_and_finalize_packs( ui, _( "Loading files" ), mods );
}

auto init::check_mods_for_errors( loading_ui &ui, const std::vector<mod_id> &opts,
                                  const check_mods_mode mode ) -> bool
{
    const dependency_tree &tree = world_generator->get_mod_manager().get_tree();

    // Deduplicated list of mods to check
    std::set<mod_id> to_check;

    for( const mod_id &id : opts ) {
        if( !id.is_valid() ) {
            std::cerr << string_format( "Unknown mod: [%s]\n", id );
            return false;
        }

        if( !tree.is_available( id ) ) {
            std::cerr << string_format(
                          "Missing dependencies: %s %s\n",
                          id, tree.get_node( id )->s_errors()
                      );
            return false;
        }

        to_check.emplace( id );
    }

    if( to_check.empty() ) {
        if( mode == check_mods_mode::all_mods ) {
            for( const mod_id &mod : world_generator->get_mod_manager().all_mods() ) {
                if( !mod->obsolete ) {
                    to_check.emplace( mod );
                }
            }
        } else {
            for( const mod_id &mod : world_generator->get_mod_manager().get_default_mods() ) {
                to_check.emplace( mod );
            }
        }
    }
    // If no mode-selected mods are available then test core data only
    if( to_check.empty() ) {
        to_check.emplace( mod_management::get_default_core_content_pack() );
    }

    // Ensure the last checked mod unloads before process exit so Lua-backed
    // mapgen functions do not outlive the active Lua state.
    on_out_of_scope clear_last_checked_data( [] { clear_loaded_data(); } );

    for( const mod_id &id : to_check ) {
        clear_loaded_data();

        world_generator->set_active_world( nullptr );
        world_generator->init();
        const std::vector<mod_id> mods_empty;
        WORLDINFO *test_world = world_generator->make_new_world( mods_empty );
        if( !test_world ) {
            std::cerr << "Failed to generate test world." << '\n';
            return false;
        }
        world_generator->set_active_world( test_world );

        std::cout << string_format( "Checking mod %s [%s]\n", id->name(), id );

        // Load all dependencies first
        auto mods_list = tree.get_dependencies_of_X_as_strings( id );
        // Load the mod itself
        mods_list.push_back( id );

        mods_list = normalize_mod_load_order( mods_list );

        try {
            load_and_finalize_packs( ui, _( "Checking mods" ), mods_list );
        } catch( const std::exception &err ) {
            std::cerr << "Error loading data: " << err.what() << '\n';
        }

        std::string world_name = world_generator->active_world->info->world_name;
        world_generator->delete_world( world_name, true );

        // TODO: Why would we need these calls?
        MAPBUFFER.clear();
        get_primary_overmapbuffer().clear();
    }

    return !debug_has_error_been_observed();
}

void init::load_soundpack_files( const std::string &soundpack_path )
{
    // Leverage DynamicDataLoader to load a soundpack.
    // It's not a mod, so we avoid the regular mod loading routines.
    // clear_loaded_data() is not needed here, tileset gets loaded on game init before any mods
    loading_ui ui( false );
    DynamicDataLoader::get_instance().load_data_from_path( soundpack_path, "sound_core", ui, false );
}
