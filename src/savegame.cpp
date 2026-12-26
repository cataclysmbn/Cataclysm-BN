#include "event/achievement.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_io.h"
#include "coordinates.h"
#include "creature_tracker.h"
#include "debug.h"
#include "dimension_info.h"
#include "item/drop_token.h"
#include "utils/enum_conversions.h"
#include "faction.h"
#include "fluid_grid.h"
#include "game.h" // IWYU pragma: associated
#include "game_constants.h"
#include "hash_utils.h"
#include "int_id.h"
#include "json.h"
#include "event/kill_tracker.h"
#include "map/bubble_origin.h"
#include "map/map.h"
#include "messages.h"
#include "game/mission.h"
#include "mongroup.h"
#include "monster.h"
#include "monster_evolution/monster_evolution.h"
#include "npc.h"
#include "options.h"
#include "output.h"
#include "overmap/omdata.h"
#include "overmap/overmap.h"
#include "overmap/overmap_types.h"
#include "overmap/overmapbuffer.h"
#include "overmap/overmapbuffer_registry.h"
#include "popup.h"
#include "regional_settings.h"
#include "scent_map.h"
#include "event/stats_tracker.h"
#include "utils/string_id.h"
#include "translations.h"
#include "ui_manager.h"
#include "weather/weather.h"
#include "game/world_type.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <ranges>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__ANDROID__)
#include "input.h"

extern std::map<std::string, std::list<input_event>> quick_shortcuts_map;
#endif

static const oter_str_id oter_omt_obsolete( "omt_obsolete" );

/*
 * Changes that break backwards compatibility should bump this number, so the game can
 * load a legacy format loader.
 */
const auto savegame_version = 30;

/*
 * This is a global set by detected version header in .sav, maps.txt, or overmap.
 * This allows loaders for classes that exist in multiple files (such as item) to have
 * support for backwards compatibility as well.
 */
int savegame_loading_version = savegame_version;

/*
 * Save to opened character.sav
 */
void game::serialize( std::ostream &fout )
{
    /*
     * Format version 12: Fully json, save the header. Weather and memorial exist elsewhere.
     * To prevent (or encourage) confusion, there is no version 8. (cata 0.8 uses v7)
     */
    // Header
    fout << "# version " << savegame_version << '\n';

    JsonOut json( fout, true ); // pretty-print

    json.start_object();
    // basic game state information.
    json.member( "turn", calendar::turn );
    const calendar_config &calendar_config = calendar::config;
    json.member( "calendar_start", calendar_config._start_of_cataclysm );
    json.member( "game_start", calendar_config._start_of_game );
    json.member( "initial_season", static_cast<int>( calendar_config._initial_season ) );
    json.member( "auto_travel_mode", auto_travel_mode );
    json.member( "run_mode", static_cast<int>( safe_mode ) );
    json.member( "manual_combat_mode", manual_combat_mode );
    json.member( "mostseen", mostseen );
    json.member( "show_zone_overlay", show_zone_overlay );
    // current map coordinates
    auto pos_sm = player_reality_bubble_origin();
    const auto pos_decomp = project_remain<coords::om>( pos_sm );
    json.member( "levx", pos_decomp.remainder.x() );
    json.member( "levy", pos_decomp.remainder.y() );
    json.member( "levz", pos_sm.z() );
    json.member( "om_x", pos_decomp.quotient.x() );
    json.member( "om_y", pos_decomp.quotient.y() );
    json.member( "reality_bubble_size", g_reality_bubble_size );

    // Save the current dimension ID (replaces the old world_type + pocket_instance_id pair)
    json.member( "current_dimension_id", current_dimension_id_.str() );
    // Save the kept pocket dimension ID so the single preserved pocket survives reload.
    // The dimension_info metadata is reconstructed on entry from the item's pocket_dimension_data.
    if( !kept_pocket_dimension_id_.is_empty() ) {
        json.member( "kept_pocket_dimension_id", kept_pocket_dimension_id_.str() );
    }

    // Save dimension bounds for bounded dimensions (pocket dimensions)
    const auto &pocket_info = m.get_mapbuffer().get_pocket_info();
    if( pocket_info ) {
        json.member( "pocket_info", pocket_info );
    }

    // Serialize all tracked dimension metadata so kept (non-active) pocket dimensions
    // retain their bounds across save/load. Without this, only the current dimension's
    // info is reconstructed after reload.
    json.member( "loaded_dimensions" );
    json.start_array();
    std::ranges::for_each( loaded_dimensions_, [&]( const auto & kv ) {
        const auto &info = kv.second;
        json.start_object();
        json.member( "dimension_id", info.id.str() );
        json.member( "world_type", info.world_type.str() );
        json.member( "display_name", info.display_name );
        if( info.pocket_info ) {
            json.member( "pocket_info", *info.pocket_info );
        }
        json.end_object();
    } );
    json.end_array();

    // grscent/typescent removed — scent values live on per-submap arrays (not serialized).

    // Then each monster
    json.member( "active_monsters", *critter_tracker );
    json.member( "stair_monsters", coming_to_stairs );

    // save stats.
    json.member( "kill_tracker", *kill_tracker_ptr );
    json.member( "stats_tracker", *stats_tracker_ptr );
    json.member( "achievements_tracker", *achievements_tracker_ptr );

    json.member( "token_provider", *token_provider_ptr );

    json.member( "safe_references" );
    json.start_object();
    json.member( "items" );
    safe_reference<item>::serialize_global( json );
    json.end_object();

    json.member( "player", u );
    Messages::serialize( json );

    json.end_object();
}

// scent_map::serialize() moved to scent_map.cpp

static void chkversion( std::istream &fin )
{
    if( fin.peek() == '#' ) {
        std::string vline;
        getline( fin, vline );
        std::string tmphash;
        std::string tmpver;
        int savedver = -1;
        std::stringstream vliness( vline );
        vliness >> tmphash >> tmpver >> savedver;
        if( tmpver == "version" && savedver != -1 ) {
            savegame_loading_version = savedver;
        }
    }
}

auto game::validate_save_json( std::istream &fin ) -> bool
{
    chkversion( fin );
    try {
        JsonIn jsin( fin );
        jsin.skip_value();
    } catch( const JsonError &jsonerr ) {
        debugmsg( "Bad save json\n%s", jsonerr.c_str() );
        return false;
    }
    return true;
}

/*
 * Parse an open .sav file.
 */
auto game::unserialize( std::istream &fin ) -> bool
{
    chkversion( fin );
    int tmpturn = 0;
    int tmpcalstart = 0;
    int tmprun = 0;
    tripoint lev;
    point com;
    JsonIn jsin( fin );
    try {
        JsonObject data = jsin.get_object();

        data.read( "turn", tmpturn );
        data.read( "calendar_start", tmpcalstart );
        calendar_config &calendar_config = calendar::config;
        calendar_config._initial_season = static_cast<season_type>( data.get_int( "initial_season",
                                          static_cast<int>( SPRING ) ) );
        // 0.E stable
        if( savegame_loading_version < 26 ) {
            tmpturn *= 6;
            tmpcalstart *= 6;
        }
        calendar::turn = calendar::turn_zero + time_duration::from_turns( tmpturn );
        calendar_config._start_of_cataclysm = calendar::turn_zero + time_duration::from_turns(
                tmpcalstart );

        if( !data.read( "game_start", calendar_config._start_of_game ) ) {
            calendar_config._start_of_game = calendar_config._start_of_cataclysm;
        }

        data.read( "auto_travel_mode", auto_travel_mode );
        data.read( "run_mode", tmprun );
        data.read( "mostseen", mostseen );
        data.read( "show_zone_overlay", show_zone_overlay );
        data.read( "levx", lev.x );
        data.read( "levy", lev.y );
        data.read( "levz", lev.z );
        data.read( "om_x", com.x );
        data.read( "om_y", com.y );
        auto saved_reality_bubble_size = g_reality_bubble_size;
        const auto has_saved_reality_bubble_size = data.read( "reality_bubble_size",
                saved_reality_bubble_size );
        if( has_saved_reality_bubble_size ) {
            // For all saves post bubble size changing PR with a bubble size
            resize_reality_bubble_to( saved_reality_bubble_size );
        } else {
            // Otherwise: default initialization
            resize_reality_bubble();
        }
        auto saved_player_abs = tripoint_abs_ms::zero();
        auto has_saved_player_abs = false;
        if( data.has_object( "player" ) ) {
            auto player_data = data.get_object( "player" );
            player_data.allow_omitted_members();
            has_saved_player_abs = player_data.read( "abs_pos", saved_player_abs );
        }

        // Load the current dimension ID before load_map so get_dimension_prefix()
        // returns the correct value.  Fall back to reconstructing it from legacy
        // world_type + pocket_instance_id fields for old saves.
        if( data.has_member( "current_dimension_id" ) ) {
            auto raw_current_dimension_id = std::string{};
            data.read( "current_dimension_id", raw_current_dimension_id );
            current_dimension_id_ = dimension_id( raw_current_dimension_id );
        } else if( data.has_member( "world_type" ) ) {
            // Legacy compat: reconstruct dimension_id from world_type + instance_id
            world_type_id wt;
            data.read( "world_type", wt );
            std::string pocket_id;
            data.read( "pocket_instance_id", pocket_id );
            if( wt.is_valid() ) {
                auto raw_current_dimension_id = wt.obj().save_prefix + pocket_id;
                if( !pocket_id.empty() && !raw_current_dimension_id.ends_with( "_" ) ) {
                    raw_current_dimension_id += "_";
                }
                current_dimension_id_ = dimension_id( raw_current_dimension_id );
            }
        }
        set_active_dimension_id( current_dimension_id_ );
        auto raw_kept_pocket_dimension_id = std::string{};
        data.read( "kept_pocket_dimension_id", raw_kept_pocket_dimension_id );
        kept_pocket_dimension_id_ = dimension_id( raw_kept_pocket_dimension_id );

        // Restore all dimension metadata.  The current dimension is also included
        // in this array, so the explicit reconstruction below becomes a fallback
        // for old saves that don't have the "loaded_dimensions" key.
        loaded_dimensions_.clear();
        if( data.has_array( "loaded_dimensions" ) ) {
            for( JsonObject dim_data : data.get_array( "loaded_dimensions" ) ) {
                auto info = dimension_info{};
                auto raw_dimension_id = std::string{};
                dim_data.read( "dimension_id", raw_dimension_id );
                info.id = dimension_id( raw_dimension_id );
                auto wt_str = std::string{};
                dim_data.read( "world_type", wt_str );
                info.world_type = world_type_id( wt_str );
                dim_data.read( "display_name", info.display_name );
                auto legacy_origin_pos_x = 0;
                auto legacy_origin_pos_y = 0;
                auto legacy_origin_pos_z = 0;
                dim_data.read( "origin_pos_x", legacy_origin_pos_x );
                dim_data.read( "origin_pos_y", legacy_origin_pos_y );
                dim_data.read( "origin_pos_z", legacy_origin_pos_z );
                if( dim_data.has_object( "pocket_info" ) ) {
                    dim_data.read( "pocket_info", info.pocket_info );
                } else if( dim_data.has_object( "bounds" ) ) {
                    auto pocket_data = pocket_dimension_data{};
                    auto bounds_obj = dim_data.get_object( "bounds" );
                    auto bounds = dimension_bounds{};
                    bounds.min_bound = tripoint_abs_sm(
                                           bounds_obj.get_int( "min_x" ),
                                           bounds_obj.get_int( "min_y" ),
                                           bounds_obj.get_int( "min_z" ) );
                    bounds.max_bound = tripoint_abs_sm(
                                           bounds_obj.get_int( "max_x" ),
                                           bounds_obj.get_int( "max_y" ),
                                           bounds_obj.get_int( "max_z" ) );
                    bounds.boundary_terrain = ter_str_id(
                                                  bounds_obj.get_string( "boundary_terrain" ) );
                    bounds.boundary_overmap_terrain = oter_str_id(
                                                          bounds_obj.get_string( "boundary_overmap_terrain" ) );
                    pocket_data.bounds = bounds;
                    info.pocket_info = pocket_data;
                }
                loaded_dimensions_[info.id] = info;
            }
        }

        // Set the calendar's active world type now that loaded_dimensions_ is populated.
        {
            auto it = loaded_dimensions_.find( current_dimension_id_ );
            if( it != loaded_dimensions_.end() ) {
                calendar::set_active_world_type( it->second.world_type.str() );
            }
        }

        // Load dimension bounds BEFORE load_map so loadn() can generate
        // boundary submaps for out-of-bounds areas
        if( data.has_object( "pocket_info" ) ) {
            pocket_dimension_data pocket_info;
            data.read( "pocket_info", pocket_info );
            m.get_mapbuffer().set_pocket_info( pocket_info );
            get_overmapbuffer( current_dimension_id_ ).set_pocket_info( pocket_info );
        }

        // Activity targets and the set of active monsters belong to the saved grid.
        // A step across a submap edge can leave its origin off-center.
        const auto saved_origin = tripoint_abs_sm( lev.x + com.x * OMAPX * 2,
                                  lev.y + com.y * OMAPY * 2, lev.z );
        auto load_origin = saved_origin;
        auto player_pos = project_to<coords::ms>(
                              saved_origin + tripoint_rel_sm( g_half_mapsize, g_half_mapsize, 0 ) );
        if( has_saved_player_abs ) {
            player_pos = saved_player_abs;
            if( !has_saved_reality_bubble_size ||
                !player_fits_bubble_origin( player_pos, saved_origin.xy() ) ) {
                load_origin = reality_bubble_origin_from_player( player_pos, g_reality_bubble_size );
            }
        } else if( has_saved_reality_bubble_size ) {
            const auto saved_player_sm = reality_bubble_center_from_origin( saved_origin,
                                         saved_reality_bubble_size );
            player_pos = project_to<coords::ms>( saved_player_sm );
            load_origin = reality_bubble_origin_from_player( player_pos, g_reality_bubble_size );
        }
        load_map( load_origin.xy(), /*pump_events=*/true );
        // Restore position without triggering movement, map shifts or monster spawns.
        u.Character::setpos( player_pos );

        safe_mode = static_cast<safe_mode_type>( tmprun );
        if( get_option<bool>( "SAFEMODE" ) && safe_mode == SAFE_MODE_OFF ) {
            safe_mode = SAFE_MODE_ON;
        }
        manual_combat_mode = false;
        data.read( "manual_combat_mode", manual_combat_mode );

        // Silently discard old grscent/typescent flat-array data; scent now lives on submaps.
        {
            std::string discard;
            data.read( "grscent", discard );
            data.read( "typescent", discard );
        }
        scent.reset();
        data.read( "active_monsters", *critter_tracker );
        // Older saves only had current-bubble monsters here and no per-monster dimension.
        for( auto &critter : all_monsters() ) {
            if( critter.get_dimension().is_empty() ) {
                critter.set_dimension( current_dimension_id_ );
            }
        }

        coming_to_stairs.clear();
        for( auto elem : data.get_array( "stair_monsters" ) ) {
            shared_ptr_fast<monster> stairtmp = make_shared_fast<monster>();
            elem.read( *stairtmp );
            if( stairtmp->get_dimension().is_empty() ) {
                stairtmp->set_dimension( current_dimension_id_ );
            }
            coming_to_stairs.push_back( stairtmp );
        }

        if( data.has_object( "kill_tracker" ) ) {
            data.read( "kill_tracker", *kill_tracker_ptr );
        } else {
            // Legacy support for when kills were stored directly in game
            std::map<mtype_id, int> kills;
            std::vector<std::string> npc_kills;
            for( const JsonMember member : data.get_object( "kills" ) ) {
                kills[mtype_id( member.name() )] = member.get_int();
            }

            for( const std::string npc_name : data.get_array( "npc_kills" ) ) {
                npc_kills.push_back( npc_name );
            }

            kill_tracker_ptr->reset( kills, npc_kills );
        }

        if( data.has_object( "safe_references" ) ) {
            for( const JsonMember member : data.get_object( "safe_references" ) ) {
                if( member.name() == "items" ) {
                    safe_reference<item>::deserialize_global( member.get_array() );
                }
            }
        }

        data.read( "player", u );
        inp_mngr.pump_events();
        data.read( "stats_tracker", *stats_tracker_ptr );
        data.read( "achievements_tracker", *achievements_tracker_ptr );
        data.read( "token_provider", token_provider_ptr );
        inp_mngr.pump_events();
        Messages::deserialize( data );

        charge_removal_blacklist::split_deferred();

    } catch( const JsonError &jsonerr ) {
        debugmsg( "Bad save json\n%s", jsonerr.c_str() );
        return false;
    }
    return true;
}

// scent_map::deserialize() moved to scent_map.cpp

#if defined(__ANDROID__)
///// quick shortcuts
void game::load_shortcuts( std::istream &fin )
{
    JsonIn jsin( fin );
    try {
        JsonObject data = jsin.get_object();

        if( get_option<bool>( "ANDROID_SHORTCUT_PERSISTENCE" ) ) {
            quick_shortcuts_map.clear();
            for( const JsonMember &member : data.get_object( "quick_shortcuts" ) ) {
                std::list<input_event> &qslist = quick_shortcuts_map[member.name()];
                for( const int i : member.get_array() ) {
                    qslist.push_back( input_event( i, input_event_t::keyboard ) );
                }
            }
        }
    } catch( const JsonError &jsonerr ) {
        debugmsg( "Bad shortcuts json\n%s", jsonerr.c_str() );
        return;
    }
}

void game::save_shortcuts( std::ostream &fout )
{
    JsonOut json( fout, true ); // pretty-print

    json.start_object();
    if( get_option<bool>( "ANDROID_SHORTCUT_PERSISTENCE" ) ) {
        json.member( "quick_shortcuts" );
        json.start_object();
        for( auto &e : quick_shortcuts_map ) {
            json.member( e.first );
            const std::list<input_event> &qsl = e.second;
            json.start_array();
            for( const auto &event : qsl ) {
                json.write( event.get_first_input() );
            }
            json.end_array();
        }
        json.end_object();
    }
    json.end_object();
}
#endif

void overmap::load_monster_groups( JsonIn &jsin )
{
    jsin.start_array();
    while( !jsin.end_array() ) {
        jsin.start_array();

        mongroup new_group;
        new_group.deserialize( jsin );

        jsin.start_array();
        tripoint_abs_sm temp;
        while( !jsin.end_array() ) {
            temp.deserialize( jsin );
            const auto proj = project_remain<coords::om>( temp );
            if( proj.quotient == pos() ) {
                new_group.abs_pos = temp;
            } else if( inbounds( project_to<coords::omt>( temp ) ) ) {
                // Legacy support, for when the stored position was local to this overmap.
                new_group.abs_pos = project_combine( pos(), temp.reinterpret_as<tripoint_om_sm>() );
            } else {
                new_group.abs_pos = temp;
            }
            add_mon_group( new_group );
        }

        jsin.end_array();
    }
}

void overmap::load_legacy_monstergroups( JsonIn &jsin )
{
    jsin.start_array();
    while( !jsin.end_array() ) {
        mongroup new_group;
        new_group.deserialize_legacy( jsin );
        add_mon_group( new_group );
    }
}

// throws std::exception
void overmap::unserialize( std::istream &fin, const std::string &file_path )
{
    chkversion( fin );
    JsonIn jsin( fin, file_path );
    jsin.start_object();
    while( !jsin.end_object() ) {
        const std::string name = jsin.get_member_name();
        if( name == "layers" ) {
            std::unordered_map<tripoint_om_omt, std::string> oter_id_migrations;
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                int count = 0;
                std::string tmp_ter;
                oter_id tmp_otid( 0 );
                for( int j = 0; j < OMAPY; j++ ) {
                    for( int i = 0; i < OMAPX; i++ ) {
                        if( count == 0 ) {
                            jsin.start_array();
                            jsin.read( tmp_ter );
                            jsin.read( count );
                            jsin.end_array();
                            if( is_oter_id_obsolete( tmp_ter ) ) {
                                for( int p = i; p < i + count; p++ ) {
                                    oter_id_migrations.emplace( tripoint_om_omt( p, j, z - OVERMAP_DEPTH ), tmp_ter );
                                }
                            } else if( oter_str_id( tmp_ter ).is_valid() ) {
                                tmp_otid = oter_id( tmp_ter );
                            } else {
                                debugmsg( "Loaded invalid oter_id '%s'", tmp_ter.c_str() );
                                tmp_otid = oter_omt_obsolete;
                            }
                        }
                        count--;
                        layer[z].terrain[i][j] = tmp_otid;
                    }
                }
                jsin.end_array();
            }
            jsin.end_array();
            migrate_oter_ids( oter_id_migrations );
        } else if( name == "region_id" ) {
            std::string new_region_id;
            jsin.read( new_region_id );
            if( settings->id != new_region_id ) {
                t_regional_settings_map_citr rit = region_settings_map.find( new_region_id );
                if( rit != region_settings_map.end() ) {
                    // TODO: optimize
                    settings = &rit->second;
                }
            }
        } else if( name == "mongroups" ) {
            load_legacy_monstergroups( jsin );
        } else if( name == "monster_groups" ) {
            load_monster_groups( jsin );
        } else if( name == "cities" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_object();
                city new_city;
                while( !jsin.end_object() ) {
                    std::string city_member_name = jsin.get_member_name();
                    if( city_member_name == "name" ) {
                        jsin.read( new_city.name );
                    } else if( city_member_name == "x" ) {
                        jsin.read( new_city.pos.x() );
                    } else if( city_member_name == "y" ) {
                        jsin.read( new_city.pos.y() );
                    } else if( city_member_name == "size" ) {
                        jsin.read( new_city.size );
                    }
                }
                cities.push_back( new_city );
            }
        } else if( name == "connections_out" ) {
            jsin.read( connections_out );
        } else if( name == "electric_grid_connections" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_array();
                tripoint_om_omt origin;
                jsin.read( origin );
                auto &conn = electric_grid_connections[origin];
                while( !jsin.end_array() ) {
                    tripoint offset;
                    jsin.read( offset );
                    for( size_t i = 0; i < conn.size(); i++ ) {
                        if( offset == six_cardinal_directions[i] ) {
                            conn.set( i, true );
                            break;
                        }
                    }
                }
            }
        } else if( name == "fluid_grid_connections" ) {
            auto &fluid_connections = fluid_grid::connections_for( *this );
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_array();
                auto origin = tripoint_om_omt{};
                jsin.read( origin );
                auto &conn = fluid_connections[origin];
                while( !jsin.end_array() ) {
                    auto offset = tripoint{};
                    jsin.read( offset );
                    const auto iter = std::ranges::find( six_cardinal_directions, offset );
                    if( iter != six_cardinal_directions.end() ) {
                        const auto index = std::distance( six_cardinal_directions.begin(), iter );
                        conn.set( index, true );
                    }
                }
            }
        } else if( name == "fluid_grid_storage" ) {
            auto &storage = fluid_grid::storage_for( *this );
            jsin.start_array();
            while( !jsin.end_array() ) {
                const auto entry = jsin.get_object();
                auto origin = tripoint_om_omt{};
                auto capacity_ml = std::int64_t{ 0 };
                entry.read( "pos", origin );
                entry.read( "capacity_ml", capacity_ml );

                auto state = fluid_grid::liquid_storage_state{
                    .stored_by_type = {},
                    .capacity = units::from_milliliter( capacity_ml )
                };
                const auto liquids = entry.get_array( "liquids" );
                std::ranges::for_each( std::views::iota( size_t{ 0 }, liquids.size() ),
                [&]( size_t i ) {
                    const auto liquid_entry = liquids.get_array( i );
                    auto liquid_entry_iter = liquid_entry.begin();
                    const auto liquid_type = itype_id( ( *liquid_entry_iter ).get_string() );
                    ++liquid_entry_iter;
                    const auto volume_ml = ( *liquid_entry_iter ).get_int64();
                    if( volume_ml > 0 ) {
                        state.stored_by_type[liquid_type] += units::from_milliliter( volume_ml );
                    }
                } );

                storage[origin] = state;
            }
        } else if( name == "radios" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_object();
                radio_tower new_radio{ point_om_sm( point_min ) };
                while( !jsin.end_object() ) {
                    const std::string radio_member_name = jsin.get_member_name();
                    if( radio_member_name == "type" ) {
                        const std::string radio_name = jsin.get_string();
                        const auto mapping =
                            std::ranges::find_if( radio_type_names,
                        [radio_name]( const std::pair<radio_type, std::string> &p ) {
                            return p.second == radio_name;
                        } );
                        if( mapping != radio_type_names.end() ) {
                            new_radio.type = mapping->first;
                        }
                    } else if( radio_member_name == "x" ) {
                        jsin.read( new_radio.pos.x() );
                    } else if( radio_member_name == "y" ) {
                        jsin.read( new_radio.pos.y() );
                    } else if( radio_member_name == "strength" ) {
                        jsin.read( new_radio.strength );
                    } else if( radio_member_name == "message" ) {
                        jsin.read( new_radio.message );
                    } else if( radio_member_name == "frequency" ) {
                        jsin.read( new_radio.frequency );
                    }
                }
                radios.push_back( new_radio );
            }
        } else if( name == "monster_map" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                tripoint_om_sm monster_location;
                monster new_monster;
                monster_location.deserialize( jsin );
                new_monster.deserialize_from_overmap( jsin, pos(), monster_location );
                monster_map->insert( std::make_pair( monster_location, std::move( new_monster ) ) );
            }
        } else if( name == "tracked_vehicles" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_object();
                om_vehicle new_tracker;
                int id;
                while( !jsin.end_object() ) {
                    std::string tracker_member_name = jsin.get_member_name();
                    if( tracker_member_name == "id" ) {
                        jsin.read( id );
                    } else if( tracker_member_name == "x" ) {
                        jsin.read( new_tracker.p.x() );
                    } else if( tracker_member_name == "y" ) {
                        jsin.read( new_tracker.p.y() );
                    } else if( tracker_member_name == "name" ) {
                        jsin.read( new_tracker.name );
                    }
                }
                vehicles[id] = new_tracker;
            }
        } else if( name == "scent_traces" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_object();
                tripoint_abs_omt pos;
                time_point time = calendar::before_time_starts;
                int strength = 0;
                while( !jsin.end_object() ) {
                    std::string scent_member_name = jsin.get_member_name();
                    if( scent_member_name == "pos" ) {
                        jsin.read( pos );
                    } else if( scent_member_name == "time" ) {
                        jsin.read( time );
                    } else if( scent_member_name == "strength" ) {
                        jsin.read( strength );
                    }
                }
                scents[pos] = scent_trace( time, strength );
            }
        } else if( name == "npcs" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                shared_ptr_fast<npc> new_npc = make_shared_fast<npc>();
                new_npc->deserialize( jsin );
                if( !new_npc->get_fac_id().str().empty() ) {
                    new_npc->set_fac( new_npc->get_fac_id() );
                }
                npcs.push_back( new_npc );
            }
        } else if( name == "overmap_special_placements" ) {
            jsin.start_array();
            while( !jsin.end_array() ) {
                jsin.start_object();
                overmap_special_id s;
                while( !jsin.end_object() ) {
                    std::string name = jsin.get_member_name();
                    if( name == "special" ) {
                        jsin.read( s );
                    } else if( name == "placements" ) {
                        jsin.start_array();
                        while( !jsin.end_array() ) {
                            jsin.start_object();
                            while( !jsin.end_object() ) {
                                std::string name = jsin.get_member_name();
                                if( name == "points" ) {
                                    jsin.start_array();
                                    while( !jsin.end_array() ) {
                                        jsin.start_object();
                                        tripoint_om_omt p;
                                        while( !jsin.end_object() ) {
                                            std::string name = jsin.get_member_name();
                                            if( name == "p" ) {
                                                jsin.read( p );
                                                overmap_special_placements[p] = s;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        } else if( name == "joins_used" ) {
            std::vector<std::pair<om_pos_dir, std::string>> flat_index;
            jsin.read( flat_index, true );
            for( const std::pair<om_pos_dir, std::string> &p : flat_index ) {
                joins_used.insert( p );
            }
        } else if( name == "mapgen_arg_storage" ) {
            jsin.read( mapgen_arg_storage, true );
        } else if( name == "mapgen_arg_index" ) {
            std::vector<std::pair<tripoint_om_omt, int>> flat_index;
            jsin.read( flat_index, true );
            for( const std::pair<tripoint_om_omt, int> &p : flat_index ) {
                mapgen_args_index.emplace( p.first, p.second );
            }
        } else {
            jsin.skip_value();
        }
    }
    sync_mapgen_args_init_flags();
}

static void unserialize_array_from_compacted_sequence( JsonIn &jsin, bool ( &array )[OMAPX][OMAPY] )
{
    int count = 0;
    bool value = false;
    for( int j = 0; j < OMAPY; j++ ) {
        for( auto &array_col : array ) {
            if( count == 0 ) {
                jsin.start_array();
                jsin.read( value );
                jsin.read( count );
                jsin.end_array();
            }
            count--;
            array_col[j] = value;
        }
    }
}

// throws std::exception
void overmap::unserialize_view( std::istream &fin, const std::string &file_path )
{
    chkversion( fin );
    JsonIn jsin( fin, file_path );
    jsin.start_object();
    while( !jsin.end_object() ) {
        const std::string name = jsin.get_member_name();
        if( name == "visible" ) {
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                unserialize_array_from_compacted_sequence( jsin, layer[z].visible );
                jsin.end_array();
            }
            jsin.end_array();
        } else if( name == "explored" ) {
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                unserialize_array_from_compacted_sequence( jsin, layer[z].explored );
                jsin.end_array();
            }
            jsin.end_array();
        } else if( name == "path" ) {
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                unserialize_array_from_compacted_sequence( jsin, layer[z].path );
                jsin.end_array();
            }
            jsin.end_array();
        } else if( name == "notes" ) {
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                while( !jsin.end_array() ) {
                    om_note tmp;
                    jsin.start_array();
                    jsin.read( tmp.p.x() );
                    jsin.read( tmp.p.y() );
                    jsin.read( tmp.text );
                    jsin.read( tmp.dangerous );
                    jsin.read( tmp.danger_radius );
                    jsin.end_array();

                    layer[z].notes.push_back( tmp );
                }
            }
            jsin.end_array();
        } else if( name == "extras" ) {
            jsin.start_array();
            for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
                jsin.start_array();
                while( !jsin.end_array() ) {
                    om_map_extra tmp;
                    jsin.start_array();
                    jsin.read( tmp.p.x() );
                    jsin.read( tmp.p.y() );
                    jsin.read( tmp.id );
                    jsin.end_array();

                    layer[z].extras.push_back( tmp );
                }
            }
            jsin.end_array();
        }
    }
}

static void serialize_array_to_compacted_sequence( JsonOut &json,
        const bool ( &array )[OMAPX][OMAPY] )
{
    int count = 0;
    int lastval = -1;
    for( int j = 0; j < OMAPY; j++ ) {
        for( const auto &array_col : array ) {
            const int value = array_col[j];
            if( value != lastval ) {
                if( count ) {
                    json.write( count );
                    json.end_array();
                }
                lastval = value;
                json.start_array();
                json.write( static_cast<bool>( value ) );
                count = 1;
            } else {
                count++;
            }
        }
    }
    json.write( count );
    json.end_array();
}

void overmap::serialize_view( std::ostream &fout ) const
{
    fout << "# version " << savegame_version << '\n';

    JsonOut json( fout, false );
    json.start_object();

    json.member( "visible" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        json.start_array();
        serialize_array_to_compacted_sequence( json, layer[z].visible );
        json.end_array();
        fout << '\n';
    }
    json.end_array();

    json.member( "explored" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        json.start_array();
        serialize_array_to_compacted_sequence( json, layer[z].explored );
        json.end_array();
        fout << '\n';
    }
    json.end_array();

    json.member( "path" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        json.start_array();
        serialize_array_to_compacted_sequence( json, layer[z].path );
        json.end_array();
        fout << '\n';
    }
    json.end_array();

    json.member( "notes" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        json.start_array();
        for( auto &i : layer[z].notes ) {
            json.start_array();
            json.write( i.p.x() );
            json.write( i.p.y() );
            json.write( i.text );
            json.write( i.dangerous );
            json.write( i.danger_radius );
            json.end_array();
            fout << '\n';
        }
        json.end_array();
    }
    json.end_array();

    json.member( "extras" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        json.start_array();
        for( auto &i : layer[z].extras ) {
            json.start_array();
            json.write( i.p.x() );
            json.write( i.p.y() );
            json.write( i.id );
            json.end_array();
            fout << '\n';
        }
        json.end_array();
    }
    json.end_array();

    json.end_object();
}

// Compares all fields except position and monsters
// If any group has monsters, it is never equal to any group (because monsters are unique)
struct mongroup_bin_eq {
    bool operator()( const mongroup &a, const mongroup &b ) const {
        return a.monsters.empty() &&
               b.monsters.empty() &&
               a.type == b.type &&
               a.radius == b.radius &&
               a.population == b.population &&
               a.target == b.target &&
               a.interest == b.interest &&
               a.dying == b.dying &&
               a.horde == b.horde &&
               a.horde_behaviour == b.horde_behaviour &&
               a.diffuse == b.diffuse;
    }
};

struct mongroup_hash {
    std::size_t operator()( const mongroup &mg ) const {
        // Note: not hashing monsters or position
        size_t ret = std::hash<mongroup_id>()( mg.type );
        cata::hash_combine( ret, mg.radius );
        cata::hash_combine( ret, mg.population );
        cata::hash_combine( ret, mg.target );
        cata::hash_combine( ret, mg.interest );
        cata::hash_combine( ret, mg.dying );
        cata::hash_combine( ret, mg.horde );
        cata::hash_combine( ret, mg.horde_behaviour );
        cata::hash_combine( ret, mg.diffuse );
        return ret;
    }
};

void overmap::save_monster_groups( JsonOut &jout ) const
{
    jout.member( "monster_groups" );
    jout.start_array();
    // Bin groups by their fields, except positions and monsters
    std::unordered_map<mongroup, std::list<tripoint_abs_sm>, mongroup_hash, mongroup_bin_eq>
    binned_groups;
    binned_groups.reserve( zg.size() );
    for( const auto &pos_group : zg ) {
        // Each group in bin adds only position
        // so that 100 identical groups are 1 group data and 100 tripoints
        auto &positions = binned_groups[pos_group.second];
        positions.emplace_back( pos_group.second.abs_pos );
    }

    for( auto &group_bin : binned_groups ) {
        jout.start_array();
        // Zero the bin position so that it isn't serialized
        // The position is stored separately, in the list
        // TODO: Do it without the copy
        mongroup saved_group = group_bin.first;
        saved_group.abs_pos = tripoint_abs_sm::zero();
        jout.write( saved_group );
        jout.write( group_bin.second );
        jout.end_array();
    }
    jout.end_array();
}

void overmap::serialize( std::ostream &fout ) const
{
    fout << "# version " << savegame_version << '\n';

    JsonOut json( fout, false );
    json.start_object();

    json.member( "layers" );
    json.start_array();
    for( int z = 0; z < OVERMAP_LAYERS; ++z ) {
        auto &layer_terrain = layer[z].terrain;
        int count = 0;
        oter_id last_tertype( -1 );
        json.start_array();
        for( int j = 0; j < OMAPY; j++ ) {
            // NOLINTNEXTLINE(modernize-loop-convert)
            for( int i = 0; i < OMAPX; i++ ) {
                oter_id t = layer_terrain[i][j];
                if( t != last_tertype ) {
                    if( count ) {
                        json.write( count );
                        json.end_array();
                    }
                    last_tertype = t;
                    json.start_array();
                    json.write( t.id() );
                    count = 1;
                } else {
                    count++;
                }
            }
        }
        json.write( count );
        // End the last entry for a z-level.
        json.end_array();
        // End the z-level
        json.end_array();
        // Insert a newline occasionally so the file isn't totally unreadable.
        fout << '\n';
    }
    json.end_array();

    // temporary, to allow user to manually switch regions during play until regionmap is done.
    json.member( "region_id", settings->id );
    fout << '\n';

    save_monster_groups( json );
    fout << '\n';

    json.member( "cities" );
    json.start_array();
    for( auto &i : cities ) {
        json.start_object();
        json.member( "name", i.name );
        json.member( "x", i.pos.x() );
        json.member( "y", i.pos.y() );
        json.member( "size", i.size );
        json.end_object();
    }
    json.end_array();
    fout << '\n';

    json.member( "connections_out", connections_out );
    fout << '\n';

    json.member( "radios" );
    json.start_array();
    for( auto &i : radios ) {
        json.start_object();
        json.member( "x", i.pos.x() );
        json.member( "y", i.pos.y() );
        json.member( "strength", i.strength );
        json.member( "type", radio_type_names[i.type] );
        json.member( "message", i.message );
        json.member( "frequency", i.frequency );
        json.end_object();
    }
    json.end_array();
    fout << '\n';

    json.member( "monster_map" );
    json.start_array();
    for( auto &i : *monster_map ) {
        i.first.serialize( json );
        i.second.serialize_for_overmap( json );
    }
    json.end_array();
    fout << '\n';

    json.member( "tracked_vehicles" );
    json.start_array();
    for( const auto &i : vehicles ) {
        json.start_object();
        json.member( "id", i.first );
        json.member( "name", i.second.name );
        json.member( "x", i.second.p.x() );
        json.member( "y", i.second.p.y() );
        json.end_object();
    }
    json.end_array();
    fout << '\n';

    json.member( "scent_traces" );
    json.start_array();
    for( const auto &scent : scents ) {
        json.start_object();
        json.member( "pos", scent.first );
        json.member( "time", scent.second.creation_time );
        json.member( "strength", scent.second.initial_strength );
        json.end_object();
    }
    json.end_array();
    fout << '\n';

    json.member( "npcs" );
    json.start_array();
    for( auto &i : npcs ) {
        json.write( *i );
    }
    json.end_array();
    fout << '\n';

    // Condense the overmap special placements so that all placements of a given special
    // are grouped under a single key for that special.
    std::map<overmap_special_id, std::vector<tripoint_om_omt>> condensed_overmap_special_placements;
    for( const auto &placement : overmap_special_placements ) {
        condensed_overmap_special_placements[placement.second].emplace_back( placement.first );
    }

    json.member( "overmap_special_placements" );
    json.start_array();
    for( const auto &placement : condensed_overmap_special_placements ) {
        json.start_object();
        json.member( "special", placement.first );
        json.member( "placements" );
        json.start_array();
        // When we have a discriminator for different instances of a given special,
        // we'd use that that group them, but since that doesn't exist yet we'll
        // dump all the points of a given special into a single entry.
        json.start_object();
        json.member( "points" );
        json.start_array();
        for( const tripoint_om_omt &pos : placement.second ) {
            json.start_object();
            json.member( "p", pos );
            json.end_object();
        }
        json.end_array();
        json.end_object();
        json.end_array();
        json.end_object();
    }
    json.end_array();
    fout << '\n';

    json.member( "electric_grid_connections" );
    json.start_array();
    for( const auto &conn : electric_grid_connections ) {
        json.start_array();
        json.write( conn.first );
        for( size_t i = 0; i < six_cardinal_directions.size(); i++ ) {
            if( conn.second[i] ) {
                json.write( six_cardinal_directions[i] );
            }
        }
        json.end_array();

    }
    json.end_array();

    const auto &fluid_connections = fluid_grid::connections_for( *this );
    json.member( "fluid_grid_connections" );
    json.start_array();
    std::ranges::for_each( fluid_connections, [&]( const auto & conn ) {
        json.start_array();
        json.write( conn.first );
        std::ranges::for_each( std::views::iota( size_t{ 0 }, six_cardinal_directions.size() ),
        [&]( size_t i ) {
            if( conn.second[i] ) {
                json.write( six_cardinal_directions[i] );
            }
        } );
        json.end_array();
    } );
    json.end_array();

    const auto &fluid_storage = fluid_grid::storage_for( *this );
    json.member( "fluid_grid_storage" );
    json.start_array();
    std::ranges::for_each( fluid_storage, [&]( const auto & entry ) {
        json.start_object();
        json.member( "pos", entry.first );
        json.member( "capacity_ml", units::to_milliliter( entry.second.capacity ) );
        json.member( "liquids" );
        json.start_array();
        std::ranges::for_each( entry.second.stored_by_type, [&]( const auto & liquid_entry ) {
            if( liquid_entry.second <= 0_ml ) {
                return;
            }
            json.start_array();
            json.write( liquid_entry.first );
            json.write( units::to_milliliter( liquid_entry.second ) );
            json.end_array();
        } );
        json.end_array();
        json.end_object();
    } );
    json.end_array();

    std::vector<std::pair<om_pos_dir, std::string>> flattened_joins_used(
                joins_used.begin(), joins_used.end() );
    json.member( "joins_used", flattened_joins_used );
    json.member( "mapgen_arg_storage", mapgen_arg_storage );
    fout << '\n';
    json.member( "mapgen_arg_index" );
    json.start_array();
    for( const std::pair<const tripoint_om_omt, int> &p : mapgen_args_index ) {
        json.start_array();
        json.write( p.first );
        json.write( p.second );
        json.end_array();
    }
    json.end_array();
    fout << '\n';

    json.end_object();
    fout << '\n';
}

////////////////////////////////////////////////////////////////////////////////////////
///// mongroup
template<typename Archive>
void mongroup::io( Archive &archive )
{
    archive.io( "type", type );
    archive.io( "abs_pos", abs_pos, tripoint_abs_sm() );
    archive.io( "radius", radius, 1u );
    archive.io( "population", population, 1u );
    archive.io( "diffuse", diffuse, false );
    archive.io( "dying", dying, false );
    archive.io( "horde", horde, false );
    archive.io( "target", target, tripoint_abs_sm() );
    archive.io( "nemesis_target", nemesis_target, tripoint_abs_sm() );
    archive.io( "interest", interest, 0 );
    archive.io( "horde_behaviour", horde_behaviour, io::empty_default_tag() );
    archive.io( "monsters", monsters, io::empty_default_tag() );
}

void mongroup::deserialize( JsonIn &data )
{
    JsonObject jo = data.get_object();
    jo.allow_omitted_members();
    io::JsonObjectInputArchive archive( jo );
    io( archive );
}

void mongroup::serialize( JsonOut &json ) const
{
    io::JsonObjectOutputArchive archive( json );
    const_cast<mongroup *>( this )->io( archive );
}

void mongroup::deserialize_legacy( JsonIn &json )
{
    json.start_object();
    while( !json.end_object() ) {
        std::string name = json.get_member_name();
        if( name == "type" ) {
            type = mongroup_id( json.get_string() );
        } else if( name == "abs_pos" ) {
            abs_pos.deserialize( json );
        } else if( name == "radius" ) {
            radius = json.get_int();
        } else if( name == "population" ) {
            population = json.get_int();
        } else if( name == "diffuse" ) {
            diffuse = json.get_bool();
        } else if( name == "dying" ) {
            dying = json.get_bool();
        } else if( name == "horde" ) {
            horde = json.get_bool();
        } else if( name == "target" ) {
            target.deserialize( json );
        } else if( name == "nemesis_target" ) {
            nemesis_target.deserialize( json );
        } else if( name == "interest" ) {
            interest = json.get_int();
        } else if( name == "horde_behaviour" ) {
            horde_behaviour = json.get_string();
        } else if( name == "monsters" ) {
            json.start_array();
            while( !json.end_array() ) {
                monster new_monster;
                new_monster.deserialize( json );
                monsters.push_back( new_monster );
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////////////
///// mapbuffer

///////////////////////////////////////////////////////////////////////////////////////
///// SAVE_MASTER (i.e. master.gsav)

void mission::unserialize_all( JsonIn &jsin )
{
    jsin.start_array();
    while( !jsin.end_array() ) {
        mission mis;
        mis.deserialize( jsin );
        add_existing( mis );
    }
}

void game::unserialize_master( std::istream &fin )
{
    savegame_loading_version = 0;
    chkversion( fin );
    if( savegame_loading_version < 11 ) {
        std::unique_ptr<static_popup>popup = std::make_unique<static_popup>();
        popup->message(
            _( "Cannot find loader for save data in old version %d, attempting to load as current version %d." ),
            savegame_loading_version, savegame_version );
        ui_manager::redraw();
        refresh_display();
    }
    try {
        // single-pass parsing example
        JsonIn jsin( fin );
        jsin.start_object();
        while( !jsin.end_object() ) {
            std::string name = jsin.get_member_name();
            if( name == "next_mission_id" ) {
                next_mission_id = jsin.get_int();
            } else if( name == "next_npc_id" ) {
                next_npc_id.deserialize( jsin );
            } else if( name == "active_missions" ) {
                mission::unserialize_all( jsin );
            } else if( name == "factions" ) {
                jsin.read( *faction_manager_ptr );
            } else if( name == "seed" ) {
                jsin.read( seed );
            } else if( name == "map_rerolls" ) {
                jsin.read( map_rerolls_ );
            } else if( name == "evolution_day_offset" ) {
                monster_evolution::set_day_offset( jsin.get_int() );
            } else if( name == "placed_unique_specials" ) {
                get_overmapbuffer( current_dimension_id_ ).deserialize_placed_unique_specials( jsin );
            } else if( name == "weather" ) {
                JsonObject w = jsin.get_object();
                w.read( "lightning", get_weather().lightning_active );
            } else {
                // silently ignore anything else
                jsin.skip_value();
            }
        }
    } catch( const JsonError &e ) {
        debugmsg( "error loading %s: %s", SAVE_MASTER, e.c_str() );
    }
}

void game::unserialize_dimension_data( std::istream &fin )
{
    savegame_loading_version = 0;
    chkversion( fin );
    if( savegame_loading_version < 11 ) {
        std::unique_ptr<static_popup>popup = std::make_unique<static_popup>();
        popup->message(
            _( "Cannot find loader for save data in old version %d, attempting to load as current version %d." ),
            savegame_loading_version, savegame_version );
        ui_manager::redraw();
        refresh_display();
    }
    try {
        // Parse dimension-specific data from JSON
        JsonIn jsin( fin );
        jsin.start_object();
        while( !jsin.end_object() ) {
            std::string name = jsin.get_member_name();
            if( name == "region_type" ) {
                // Load the region type for this dimension
                jsin.read( get_overmapbuffer( current_dimension_id_ ).current_region_type );
            } else {
                // Skip unknown members for forward/backward compatibility
                // (e.g., DDA's "overmapbuffer", "weather", "placed_unique_specials")
                jsin.skip_value();
            }
        }
    } catch( const JsonError &e ) {
        debugmsg( "error loading %s: %s", SAVE_DIMENSION_DATA, e.c_str() );
    }
}

void mission::serialize_all( JsonOut &json )
{
    json.start_array();
    for( auto &e : get_all_active() ) {
        e->serialize( json );
    }
    json.end_array();
}

void game::serialize_master( std::ostream &fout )
{
    fout << "# version " << savegame_version << '\n';
    try {
        JsonOut json( fout, true ); // pretty-print
        json.start_object();

        json.member( "next_mission_id", next_mission_id );
        json.member( "next_npc_id", next_npc_id );

        json.member( "active_missions" );
        mission::serialize_all( json );

        json.member( "placed_unique_specials" );
        get_overmapbuffer( current_dimension_id_ ).serialize_placed_unique_specials( json );

        json.member( "factions", *faction_manager_ptr );
        json.member( "seed", seed );
        json.member( "map_rerolls", map_rerolls_ );
        json.member( "evolution_day_offset", monster_evolution::day_offset() );

        json.member( "weather" );
        json.start_object();
        json.member( "lightning", get_weather().lightning_active );
        json.end_object();

        json.end_object();
    } catch( const JsonError &e ) {
        debugmsg( "error saving to %s: %s", SAVE_MASTER, e.c_str() );
    }
}

void game::serialize_dimension_data( std::ostream &fout )
{
    fout << "# version " << savegame_version << '\n';

    try {
        JsonOut json( fout, true ); // pretty-print
        json.start_object();

        // Save the region type for this dimension
        // This allows different dimensions to have different regional settings
        json.member( "region_type", get_overmapbuffer( current_dimension_id_ ).current_region_type );

        // Note: BN doesn't use DDA's global_state or weather_manager
        // Those are stored differently in BN's architecture

        json.end_object();
    } catch( const JsonError &e ) {
        debugmsg( "error saving to %s: %s", SAVE_DIMENSION_DATA, e.c_str() );
    }
}

void faction_manager::serialize( JsonOut &jsout ) const
{
    std::vector<faction> local_facs;
    local_facs.reserve( factions.size() );
    for( auto &elem : factions ) {
        local_facs.push_back( elem.second );
    }
    jsout.write( local_facs );
}

void faction_manager::deserialize( JsonIn &jsin )
{
    if( jsin.test_object() ) {
        // whoops - this recovers factions saved under the wrong format.
        jsin.start_object();
        while( !jsin.end_object() ) {
            faction add_fac;
            add_fac.id = faction_id( jsin.get_member_name() );
            jsin.read( add_fac );
            faction *old_fac = get( add_fac.id, false );
            if( old_fac ) {
                *old_fac = add_fac;
                // force a revalidation of add_fac
                get( add_fac.id, false );
            } else {
                factions[add_fac.id] = add_fac;
            }
        }
    } else if( jsin.test_array() ) {
        // how it should have been serialized.
        jsin.start_array();
        while( !jsin.end_array() ) {
            faction add_fac;
            jsin.read( add_fac );
            faction *old_fac = get( add_fac.id, false );
            if( old_fac ) {
                *old_fac = add_fac;
                // force a revalidation of add_fac
                get( add_fac.id, false );
            } else {
                factions[add_fac.id] = add_fac;
            }
        }
    }
}

void Creature_tracker::deserialize( JsonIn &jsin )
{
    clear();
    jsin.start_array();
    while( !jsin.end_array() ) {
        // TODO: would be nice if monster had a constructor using JsonIn or similar, so this could be one statement.
        auto mptr = make_shared_fast<monster>();
        jsin.read( *mptr );
        if( const auto existing_mon_ptr = find( mptr->bub_pos() ) ) {
            if( !existing_mon_ptr->is_hallucination() && !mptr->is_hallucination() ) {
                DebugLog( DL::Warn, DC::Game ) << "Skipping duplicate active monster "
                                               << mptr->disp_name() << " at " << mptr->bub_pos();
                continue;
            }
        }
        add( mptr );
    }
}

void Creature_tracker::serialize( JsonOut &jsout ) const
{
    jsout.start_array();
    for( const auto &monster_ptr : monsters_list ) {
        jsout.write( *monster_ptr );
    }
    jsout.end_array();
}

void overmapbuffer::serialize_placed_unique_specials( JsonOut &json ) const
{
    json.write_as_array( placed_unique_specials );
}

void overmapbuffer::deserialize_placed_unique_specials( JsonIn &jsin )
{
    placed_unique_specials.clear();
    jsin.start_array();
    while( !jsin.end_array() ) {
        placed_unique_specials.emplace( jsin.get_string() );
    }
}
