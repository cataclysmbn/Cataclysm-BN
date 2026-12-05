#include "init.h"

#include "event/achievement.h"
#include "activity_type.h"
#include "addiction.h"
#include "item/ammo.h"
#include "item/ammo_effect.h"
#include "anatomy.h"
#include "artifact.h"
#include "game/ascii_art.h"
#include "behavior/behavior.h"
#include "bionics.h"
#include "game/bodypart.h"
#include "cata_utility.h"
#include "catalua.h"
#include "catalua/catalua_impl.h"
#include "character_value.h"
#include "item/clothing_mod.h"
#include "clzones.h"
#include "construction.h"
#include "craft/construction_category.h"
#include "craft/construction_group.h"
#include "crafting_gui.h"
#include "creature.h"
#include "cursesdef.h"
#include "debug.h"
#include "utils/dependency_tree.h"
#include "dialogue.h"
#include "game/disease.h"
#include "effect.h"
#include "enchantments/enchantment.h"
#include "enchantments/enchantment_condition.h"
#include "enchantments/enchantment_flag.h"
#include "enchantments/enchantment_value.h"
#include "enchantments/enchantment_vision.h"
#include "event/event_statistics.h"
#include "faction.h"
#include "item/fault.h"
#include "filesystem.h"
#include "flag.h"
#include "game/flag_trait.h"
#include "fstream_utils.h"
#include "gates.h"
#include "item/harvest.h"
#include "item/item_action.h"
#include "item_category.h"
#include "item_factory.h"
#include "json.h"
#include "language.h"
#include "loading_ui.h"
#include "utils/lru_cache.h"
#include "catalua/lua_sidebar_widgets.h"
#include "magic/magic.h"
#include "magic/magic_ter_furn_transform.h"
#include "map/emit.h"
#include "map/field_type.h"
#include "map/map_feature_descriptions.h"
#include "map/mapbuffer.h"
#include "map/mapdata.h"
#include "mapgen/map_extras.h"
#include "mapgen/mapgen.h"
#include "mapgen/mapgen_async.h"
#include "mapgen/mapgen_color_palette.h"
#include "martialarts.h"
#include "item/material.h"
#include "utils/json_files.h"
#include "utils/memory_stream.h"
#include "game/mission.h"
#include "mod_manager.h"
#include "game/monfaction.h"
#include "mongroup.h"
#include "monstergenerator.h"
#include "morale_types.h"
#include "mutation.h"
#include "mutation_data.h"
#include "npc.h"
#include "npc_class.h"
#include "options.h"
#include "sdl/overlay_ordering.h"
#include "overmap/omdata.h"
#include "overmap/overmap.h"
#include "overmap/overmap_connection.h"
#include "overmap/overmap_location.h"
#include "overmap/overmap_special.h"
#include "overmap/overmapbuffer.h"
#include "panels.h"
#include "game/perk.h"
#include "profession.h"
#include "craft/recipe_dictionary.h"
#include "craft/recipe_groups.h"
#include "regional_settings.h"
#include "requirements.h"
#include "sdl/rotatable_symbols.h"
#include "scenario.h"
#include "scent_map.h"
#include "sdltiles.h"
#include "skill.h"
#include "game/skill_boost.h"
#include "sounds.h"
#include "speech.h"
#include "start_location.h"
#include "utils/string_formatter.h"
#include "text_snippets.h"
#include "translations.h"
#include "trap.h"
#include "trap_hunting.h"
#include "type_id.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle_group.h"
#include "vehicle/vehicle_palette.h"
#include "item/vitamin.h"
#include "weather/weather.h"
#include "weather/weather_gen.h"
#include "weather/weather_type.h"
#include "game/world_type.h"
#include "worldfactory.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <exception>
#include <fstream>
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

/// Data files read since the last finalization. Finalization re-parses parts of them
/// (deferred objects, mapgen), so keeping the streams lets it reuse both their contents
/// and the JSON structure already scanned while loading.
using loaded_files = std::unordered_map<std::string, shared_ptr_fast<memory_istream>>;

auto loaded_data_files() -> loaded_files & // *NOPAD*
{
    static auto files = loaded_files{};
    return files;
}

} // namespace

struct DynamicDataLoader::cached_streams {
    lru_cache<std::string, shared_ptr_fast<memory_istream>> cache;
};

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

shared_ptr_fast<std::istream> DynamicDataLoader::get_cached_stream( const std::string &path )
{
    assert( !finalized && "Cannot open data file after finalization." );
    assert( stream_cache && "Stream cache is only available during finalization" );
    // Threads finalizing data in parallel each stick to their own files, so only
    // files outside the registry need the lock.
    if( const auto loaded = loaded_data_files().find( path ); loaded != loaded_data_files().end() ) {
        // Only the registry holds it, so nobody else is reading from it.
        if( loaded->second.use_count() == 1 ) {
            return loaded->second;
        }
        return make_shared_fast<memory_istream>( loaded->second->contents() );
    }
    static auto cache_mutex = std::mutex{};
    const auto lock = std::lock_guard( cache_mutex );
    shared_ptr_fast<memory_istream> cached = stream_cache->cache.get( path, nullptr );
    // Create a new stream if the file is not opened yet, or if some code is still
    // using the previous stream (in such case, `cached` and `stream_cache` have
    // two references to the stream, hence the test for > 2).
    if( !cached ) {
        cached = make_shared_fast<memory_istream>( read_entire_file( path ) );
    } else if( cached.use_count() > 2 ) {
        cached = make_shared_fast<memory_istream>( cached->contents() );
    }
    stream_cache->cache.insert( 8, path, cached );
    return cached;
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
                    shared_ptr_fast<std::istream> stream = get_cached_stream( *it->first.path );
                    JsonIn jsin( *stream, it->first );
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
                    debugmsg( "JSON source location has null path when reporting circular dependency" );
                } else {
                    try {
                        throw_error_at_json_loc( elem.first,
                                                 "JSON contains circular dependency, this object is discarded" );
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
        debugmsg( "tried to insert a second handler for type %s into the DynamicDataLoader", type.c_str() );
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
        debugmsg( "tried to insert a second handler for type %s into the DynamicDataLoader", type.c_str() );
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
        debugmsg( "tried to insert a second handler for type %s into the DynamicDataLoader", type.c_str() );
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
    add( "json_flag", &json_flag::load_all );
    add( "mutation_flag", &json_trait_flag::load_all );
    add( "fault", &fault::load_fault );
    add( "field_type", &field_types::load );
    add( "weather_type", &weather_types::load );
    add( "weather_pattern", &weather_patterns::load );
    add( "base_weather", &base_weathers::load );
    add( "world_type", &world_types::load );
    add( "ammo_effect", &ammo_effects::load );
    add( "emit", &emit::load_emit );
    add( "activity_type", &activity_type::load );
    add( "vitamin", &vitamin::load_vitamin );
    add( "material", &materials::load );
    add( "bionic", &bionic_data::load_bionic );
    add( "profession", &profession::load_profession );
    add( "profession_item_substitutions", &profession::load_item_substitutions );
    add( "skill", &Skill::load_skill );
    add( "skill_display_type", &SkillDisplayType::load );
    add( "dream", &dreams::load );
    add( "mutation_category", &mutation_category_trait::load );
    add( "mutation_type", &load_mutation_type );
    add( "mutation", &mutation_branch::load_trait );
    add( "furniture", &load_furniture );
    add( "terrain", &load_terrain );
    add( "monstergroup", &MonsterGroup::load_monster_groups );
    add( "MONSTER_BLACKLIST", &MonsterGroupManager::LoadMonsterBlacklist );
    add( "MONSTER_WHITELIST", &MonsterGroupManager::LoadMonsterWhitelist );
    add( "speech", &load_speech );
    add( "ammunition_type", &ammunition_type::load_ammunition_type );
    add( "start_location", &start_locations::load );
    add( "scenario", &scenario::load_scenario );
    add( "SCENARIO_BLACKLIST", &scen_blacklist::load_scen_blacklist );
    add( "skill_boost", &skill_boost::load_boost );
    add( "enchantment", &enchantment::load_enchantment );
    add( "enchantment_value", &enchantment_value::load_enchantment_values );
    add( "enchantment_flag", &enchantment_flag::load_enchantment_flags );
    add( "enchantment_condition", &enchantment_condition::load_enchantment_conditions );
    add( "enchantment_vision", &enchantment_vision::load_enchantment_vision );
    add( "character_value", &character_value::load_character_values );
    add( "hit_range", &Creature::load_hit_range );
    add( "scent_type", &scent_type::load_scent_type );
    add( "disease_type", &disease_type::load_disease_type );
    add( "ascii_art", &ascii_art::load_ascii_art );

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

    add( "vehicle_part",  &vpart_info::load_vehicle_parts );
    add( "vehicle_color_palette",  &VehiclePalette::load_palette );
    add( "vehicle",  &vehicle_prototype::load );
    add( "vehicle_group",  &VehicleGroup::load );
    add( "vehicle_placement",  &VehiclePlacement::load );
    add( "vehicle_spawn",  &VehicleSpawn::load );

    add( "requirement", []( const JsonObject & jo ) {
        requirement_data::load_requirement( jo );
    } );
    add( "trap", &trap::load_trap );
    add( "hunting_habitat", &hunting_habitat::load_hunting_habitat );
    add( "hunting_bait", &hunting_bait::load_hunting_bait );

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

    add( "ITEM_CATEGORY", &item_category::load_item_cat );

    add( "MIGRATION", []( const JsonObject & jo ) {
        item_controller->load_migration( jo );
    } );

    add( "charge_removal_blacklist", charge_removal_blacklist::load );
    add( "to_cbc_migration", to_cbc_migration::load );

    add( "MONSTER", []( const JsonObject & jo, const std::string & src ) {
        MonsterGenerator::generator().load_monster( jo, src );
    } );
    add( "SPECIES", []( const JsonObject & jo, const std::string & src ) {
        MonsterGenerator::generator().load_species( jo, src );
    } );

    add( "LOOT_ZONE", &zone_type::load_zones );
    add( "monster_adjustment", &load_monster_adjustment );
    add( "recipe_category", &load_recipe_category );
    add( "recipe",  &recipe_dictionary::load_recipe );
    add( "uncraft", &recipe_dictionary::load_uncraft );
    add( "nested_category", &recipe_dictionary::load_nested_category );
    add( "recipe_group",  &recipe_group::load );

    add( "tool_quality", &quality::load_static );
    add( "technique", &load_technique );
    add( "weapon_category", &weapon_category::load_weapon_categories );
    add( "martial_art", &load_martial_art );
    add( "effect_type", &effect_type::load_effect_types );
    add( "oter_id_migration", &overmap::load_oter_id_migration );
    add( "overmap_terrain", &overmap_terrains::load );
    add( "construction_category", &construction_categories::load );
    add( "construction_group", &construction_groups::load );
    add( "construction", &constructions::load );
    add( "mapgen_color_palette",  &MapgenColorPalette::load_palette );
    add( "mapgen", &load_mapgen );
    add( "overmap_land_use_code", &overmap_land_use_codes::load );
    add( "overmap_connection", &overmap_connections::load );
    add( "overmap_location", &overmap_locations::load );
    add( "overmap_special", &overmap_specials::load );
    add( "city_building", &city_buildings::load );
    add( "map_extra", &MapExtras::load );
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
    add( "npc_class", &npc_class::load_npc_class );
    add( "talk_topic", &load_talk_topic );
    add( "behavior", &behavior::load_behavior );

    add( "MONSTER_FACTION", &monfactions::load_monster_faction );

    add( "sound_effect", &sfx::load_sound_effects );
    add( "sound_effect_preload", &sfx::load_sound_effect_preload );
    add( "playlist", &sfx::load_playlist );

    add( "gate", &gates::load );
    add( "overlay_order", &load_overlay_ordering );
    add( "mission_definition", []( const JsonObject & jo, const std::string & src ) {
        mission_type::load_mission_type( jo, src );
    } );
    add( "harvest", []( const JsonObject & jo, const std::string & src ) {
        harvest_list::load( jo, src );
    } );

    add( "monster_attack", []( const JsonObject & jo, const std::string & src ) {
        MonsterGenerator::generator().load_monster_attack( jo, src );
    } );
    add( "palette", mapgen_palette::load );
    add( "rotatable_symbol", &rotatable_symbols::load );
    add( "body_part", &body_part_type::load_bp );
    add( "anatomy", &anatomy::load_anatomy );
    add( "addiction_type", &addiction_type_data::load_type );
    add( "morale_type", &morale_type_data::load_type );
    add( "SPELL", &spell_type::load_spell );
    add( "clothing_mod", &clothing_mods::load );
    add( "ter_furn_transform", &ter_furn_transform::load_transform );
    add( "event_transformation", &event_transformation::load_transformation );
    add( "event_statistic", &event_statistic::load_statistic );
    add( "score", &score::load_score );
    add( "achievement", &achievement::load_achievement );
    add( "named_color", &RGBColor::load_named_color );
    add( "perk", &perk::load_perks );
    add( "vehicle_blacklist", &vehicle_prototype::load_vehicle_blacklist );
#if defined(TILES)
    add( "mod_tileset", &load_mod_tileset );
#else
    // No TILES - no tilesets
    add( "mod_tileset", &load_ignored_type );
#endif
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

    // get a list of all files in the directory
    str_vec files;
    if( mod_interactions ) {
        std::string general_mod_interact_path = path + "/mod_interactions";
        if( dir_exist( general_mod_interact_path ) ) {
            auto &mods = world_generator->active_world->info->active_mod_order;
            for( mod_id mod_info_id : mods ) {
                std::string mod_interact_path = general_mod_interact_path + "/" + mod_info_id.str();
                if( dir_exist( mod_interact_path ) ) {
                    std::ranges::copy( get_json_files( mod_interact_path ), std::back_inserter( files ) );
                }
            }
        }
        if( files.empty() ) {
            return;
        }
    } else {
        files = get_files_from_path_exclude( ".json", "mod_interactions", path, true )
                | std::views::filter( is_json_file ) | std::ranges::to<std::vector>();
    }

    if( files.empty() ) {
        std::ifstream tmp( path.c_str(), std::ios::in );
        if( tmp ) {
            // path is actually a file, don't checking the extension,
            // assume we want to load this file anyway
            files.push_back( path );
        }
    }
    // iterate over each file
    for( auto &files_i : files ) {
        const std::string &file = files_i;
        // read the whole file into ram
        auto stream = make_shared_fast<memory_istream>( read_entire_file( file ) );
        loaded_data_files().insert_or_assign( file, stream );
        try {
            // parse it
            JsonIn jsin( *stream, file );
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
        // if there's anything else in the file, it's an error.
        jsin.eat_whitespace();
        if( jsin.good() ) {
            jsin.error( string_format( "expected single-object file but found '%c'", jsin.peek() ) );
        }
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
    loaded_data_files().clear();
    get_options().external_overrides.clear();

    //Moved to the top as a temp hack until vehicles are made into game objects
    vehicle_prototype::reset();
    cleanup_arenas();

    achievement::reset();
    activity_type::reset();
    ammo_effects::reset();
    ammunition_type::reset();
    anatomy::reset();
    ascii_art::reset();
    behavior::reset();
    bionic_data::reset();
    body_part_type::reset();
    charge_removal_blacklist::reset();
    character_value::reset();
    clear_techniques_and_martial_arts();
    clothing_mods::reset();
    construction_categories::reset();
    construction_groups::reset();
    constructions::reset();
    Creature::reset_hit_range();
    disease_type::reset();
    dreams::clear();
    emit::reset();
    enchantment::reset();
    enchantment_value::reset();
    enchantment_flag::reset();
    enchantment_condition::reset();
    enchantment_vision::reset();
    event_statistic::reset();
    event_transformation::reset();
    faction_template::reset();
    fault::reset();
    field_types::reset();
    gates::reset();
    harvest_list::reset();
    item_action_generator::generator().reset();
    item_controller->reset();
    json_flag::reset();
    json_trait_flag::reset();
    MapExtras::reset();
    map_feature_descriptions::reset_map_feature_descriptions();
    MapgenColorPalette::reset();
    mapgen_palette::reset();
    materials::reset();
    mission_type::reset();
    monfactions::reset();
    MonsterGenerator::generator().reset();
    MonsterGroup::reset();
    addiction_type_data::reset();
    morale_type_data::reset();
    mutation_branch::reset_all();
    mutation_category_trait::reset();
    mutations_category.clear();
    npc_class::reset_npc_classes();
    npc_template::reset();
    overmap_connections::reset();
    overmap_land_use_codes::reset();
    overmap_locations::reset();
    overmap_specials::reset();
    overmap_terrains::reset();
    overmap::reset_oter_id_migrations();
    profession::reset();
    quality::reset();
    recipe_dictionary::reset();
    recipe_group::reset();
    requirement_data::reset();
    effect_type::reset();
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
    scenario::reset();
    scent_type::reset();
    score::reset();
    skill_boost::reset();
    Skill::reset();
    SkillDisplayType::reset();
    SNIPPET.clear_snippets();
    spell_type::reset_all();
    start_locations::reset();
    ter_furn_transform::reset_all();
    to_cbc_migration::reset();
    trap::reset();
    hunting_habitat::reset();
    hunting_bait::reset();
    unload_talk_topics();
    VehicleGroup::reset();
    VehiclePalette::reset();
    VehiclePlacement::reset();
    VehicleSpawn::reset();
    vitamin::reset();
    vpart_info::reset();
    weapon_category::reset();
    weather_types::reset();
    weather_patterns::reset();
    base_weathers::reset();
    world_types::reset();
    zone_type::reset_zones();
    l10n_data::unload_mod_catalogues();
    RGBColor::unload_names();
    perk::reset();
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
    assert( !stream_cache && "Expected stream cache to be null before finalization" );

    on_out_of_scope reset_stream_cache( [this]() {
        stream_cache.reset();
        loaded_data_files().clear();
    } );
    stream_cache = std::make_unique<cached_streams>();

    ui.new_context( _( "Finalizing" ) );

    using named_entry = std::pair<std::string, std::function<void()>>;
    const std::vector<named_entry> entries = {{
            { _( "Flags" ), &json_flag::finalize_all },
            { _( "Mutation Flags" ), &json_trait_flag::finalize_all },
            { _( "Body parts" ), &body_part_type::finalize_all },
            { _( "Bionics" ), &bionic_data::finalize_all },
            { _( "Weather types" ), &weather_types::finalize_all },
            { _( "Weather patterns" ), &weather_patterns::finalize_all },
            { _( "Base weather" ), &base_weathers::finalize_all },
            { _( "World types" ), &world_types::finalize_all },
            { _( "Field types" ), &field_types::finalize_all },
            { _( "Ammo effects" ), &ammo_effects::finalize_all },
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
            { _( "Vehicle parts" ), &vpart_info::finalize_all },
            { _( "Vehicle Groupss" ), &VehicleGroup::finalize },
            { _( "Traps" ), &trap::finalize },
            { _( "Hunting habitats" ), &hunting_habitat::finalize },
            { _( "Hunting baits" ), &hunting_bait::finalize },
            { _( "Terrain" ), &set_ter_ids },
            { _( "Furniture" ), &finalize_furn },
            { _( "Overmap land use codes" ), &overmap_land_use_codes::finalize },
            { _( "Overmap terrain" ), &overmap_terrains::finalize },
            { _( "Overmap connections" ), &overmap_connections::finalize },
            { _( "Overmap specials" ), &overmap_specials::finalize },
            { _( "Overmap locations" ), &overmap_locations::finalize },
            { _( "Start locations" ), &start_locations::finalize_all },
            { _( "Zone manager" ), &zone_manager::reset_manager },
            { _( "Vehicle prototypes" ), &vehicle_prototype::finalize },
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
            { _( "Mapgen parameters" ), &overmap_specials::finalize_mapgen_parameters },
            {
                _( "Monster types" ), []()
                {
                    MonsterGenerator::generator().finalize_mtypes();
                }
            },
            { _( "Monster groups" ), &MonsterGroup::finalize_all },
            { _( "Monster factions" ), &monfactions::finalize },
            { _( "Factions" ), &npc_factions::finalize },
            { _( "Constructions" ), &constructions::finalize },
            { _( "Crafting recipes" ), &recipe_dictionary::finalize },
            { _( "Recipe groups" ), &recipe_group::check },
            { _( "Martial arts" ), &finialize_martial_arts },
            { _( "NPC classes" ), &npc_class::finalize_all },
            { _( "Missions" ), &mission_type::finalize },
            { _( "Behaviors" ), &behavior::finalize },
            { _( "Harvest lists" ), &harvest_list::finalize_all },
            { _( "Anatomies" ), &anatomy::finalize_all },
            { _( "Mutations" ), &mutation_branch::finalize },
            { _( "Achievements" ), &achievement::finalize },
            { _( "Localization" ), &l10n_data::load_mod_catalogues },
            { _( "Enchantments" ), &enchantment::finalize_all },
            { _( "Perks" ), &perk::finalize_all },
            { _( "Effects" ), &effect_type::finalize_all },
#if defined(TILES)
            { _( "Tileset" ), &load_tileset },
#endif
        }
    };

    for( const named_entry &e : entries ) {
        ui.add_entry( e.first );
    }

    ui.show();
    for( const named_entry &e : entries ) {
        e.second();
        ui.proceed();
    }
}

void DynamicDataLoader::check_consistency( loading_ui &ui )
{
    ui.new_context( _( "Verifying" ) );

    using named_entry = std::pair<std::string, std::function<void()>>;
    const std::vector<named_entry> entries = {{
            { _( "Flags" ), &json_flag::check_consistency },
            { _( "Mutation Flags" ), &json_trait_flag::check_consistency },
            {
                _( "Crafting requirements" ), []()
                {
                    requirement_data::check_consistency();
                }
            },
            { _( "Addiction types" ), &addiction_type_data::check_all },
            { _( "Vitamins" ), &vitamin::check_consistency },
            { _( "Weather types" ), &weather_types::check_consistency },
            { _( "Weather patterns" ), &weather_patterns::check_consistency },
            { _( "Base weather" ), &base_weathers::check_consistency },
            { _( "World types" ), &world_types::check_consistency },
            { _( "Field types" ), &field_types::check_consistency },
            { _( "Ammo effects" ), &ammo_effects::check_consistency },
            { _( "Emissions" ), &emit::check_consistency },
            { _( "Activities" ), &activity_type::check_consistency },
            {
                _( "Items" ), []()
                {
                    item_controller->check_definitions();
                }
            },
            { _( "Materials" ), &materials::check },
            { _( "Engine faults" ), &fault::check_consistency },
            { _( "Vehicle parts" ), &vpart_info::check_consistency },
            { _( "Vehicle palettes" ), &VehiclePalette::check_definitions },
            { _( "Vehicle groups" ), &VehicleGroup::check },
            { _( "Mapgen definitions" ), &check_mapgen_definitions },
            { _( "Mapgen Color palettes" ), &MapgenColorPalette::check_definitions },
            { _( "Mapgen palettes" ), &mapgen_palette::check_definitions },
            {
                _( "Monster types" ), []()
                {
                    MonsterGenerator::generator().check_monster_definitions();
                }
            },
            { _( "Monster groups" ), &MonsterGroup::check_consistency },
            { _( "Furniture and terrain" ), &check_furniture_and_terrain },
            { _( "Constructions" ), &constructions::check_consistency },
            { _( "Construction sequences" ), &constructions::check_consistency },
            { _( "Professions" ), &profession::check_definitions },
            { _( "Scenarios" ), &scenario::check_definitions },
            { _( "Martial arts" ), &check_martialarts },
            { _( "Mutations" ), &mutation_branch::check_consistency },
            { _( "Mutation Categories" ), &mutation_category_trait::check_consistency },
            { _( "Overmap land use codes" ), &overmap_land_use_codes::check_consistency },
            { _( "Overmap connections" ), &overmap_connections::check_consistency },
            { _( "Overmap terrain" ), &overmap_terrains::check_consistency },
            { _( "Overmap locations" ), &overmap_locations::check_consistency },
            { _( "Overmap specials" ), &overmap_specials::check_consistency },
            { _( "Map extras" ), &MapExtras::check_consistency },
            { _( "Start locations" ), &start_locations::check_consistency },
            { _( "Regional settings" ), &check_regional_settings },
            { _( "Ammunition types" ), &ammunition_type::check_consistency },
            { _( "Traps" ), &trap::check_consistency },
            { _( "Hunting habitats" ), &hunting_habitat::check_consistency },
            { _( "Hunting baits" ), &hunting_bait::check_consistency },
            { _( "Bionics" ), &bionic_data::check_consistency },
            { _( "Gates" ), &gates::check },
            { _( "NPC classes" ), &npc_class::check_consistency },
            { _( "Behaviors" ), &behavior::check_consistency },
            { _( "Mission types" ), &mission_type::check_consistency },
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
            { _( "Spells" ), &spell_type::check_consistency },
            { _( "Enchantments" ), &enchantment::check_consistency },
            { _( "Enchantment Values" ), &enchantment_value::check_consistency },
            { _( "Enchantment Flags" ), &enchantment_flag::check_consistency },
            { _( "Enchantment Conditions" ), &enchantment_condition::check_consistency },
            { _( "Enchantment Vision" ), &enchantment_vision::check_consistency },
            { _( "Character Value" ), &character_value::check_consistency },
            { _( "Transformations" ), &event_transformation::check_consistency },
            { _( "Statistics" ), &event_statistic::check_consistency },
            { _( "Scent types" ), &scent_type::check_scent_consistency },
            { _( "Scores" ), &score::check_consistency },
            { _( "Achievements" ), &achievement::check_consistency },
            { _( "Disease types" ), &disease_type::check_disease_consistency },
            { _( "Factions" ), &faction_template::check_consistency },
            { _( "Effects" ), &effect_type::check_consistency },
            { _( "Perks" ), &perk::check_consistency },
        }
    };

    for( const named_entry &e : entries ) {
        ui.add_entry( e.first );
    }

    ui.show();
    for( const named_entry &e : entries ) {
        e.second();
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

#if defined(TILES)
    // The tileset loads last, but decoding its images can start now on idle threads.
    tileset_loading::decode_images_ahead();
    const auto discard_tileset_images = on_out_of_scope(
                                            &tileset_loading::discard_images_decoded_ahead );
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
