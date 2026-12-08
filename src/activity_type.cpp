#include "activity_type.h"

#include <cmath>
#include <functional>
#include <map>
#include <utility>

#include "activity_actor.h"
#include "activity_handlers.h"
#include "activity_speed.h"
#include "utils/assign.h"
#include "character.h"
#include "character_functions.h"
#include "debug.h"
#include "flag.h"
#include "utils/enum_conversions.h"
#include "json.h"
#include "ret_val.h"
#include "sounds.h"
#include "utils/string_formatter.h"
#include "translations.h"
#include "type_id.h"
#include "game.h"
#include "player_activity.h"
#include "item.h"
// activity_type functions
static std::map< activity_id, activity_type > activity_type_all;

/** @relates string_id */
template<>
const activity_type &string_id<activity_type>::obj() const
{
    const auto found = activity_type_all.find( *this );
    if( found == activity_type_all.end() ) {
        debugmsg( "Tried to get invalid activity_type: %s", c_str() );
        static const activity_type null_activity_type {};
        return null_activity_type;
    }
    return found->second;
}

/** @relates string_id */
template<>
bool string_id<activity_type>::is_valid() const
{
    const auto found = activity_type_all.find( *this );
    return found != activity_type_all.end();
}

namespace io
{
template<>
std::string enum_to_string<activity_bubble_effect>( activity_bubble_effect data )
{
    switch( data ) {
        // *INDENT-OFF*
        case activity_bubble_effect::none:   return "none";
        case activity_bubble_effect::mobile: return "mobile";
        case activity_bubble_effect::idle:   return "idle";
        case activity_bubble_effect::last:   break;
        // *INDENT-ON*
    }
    debugmsg( "Invalid activity_bubble_effect", data );
    return "none";
}
} // namespace io



void activity_type::load( const JsonObject &jo )
{
    activity_type result;

    result.id_ = activity_id( jo.get_string( "id" ) );
    assign( jo, "rooted", result.rooted_, true );
    assign( jo, "verb", result.verb_, true );
    assign( jo, "suspendable", result.suspendable_, true );
    assign( jo, "no_resume", result.no_resume_, true );
    assign( jo, "special", result.special_, false );
    assign( jo, "multi_activity", result.multi_activity_, false );
    assign( jo, "refuel_fires", result.refuel_fires, false );
    assign( jo, "auto_needs", result.auto_needs, false );
    assign( jo, "verbose_tooltip", result.verbose_tooltip_, false );
    assign( jo, "rest_amount", result.rest_amount_, false );
    assign( jo, "suppress_comfort_lines", result.suppress_comfort_lines_, false );
    result.bubble_effect_ = jo.get_enum_value<activity_bubble_effect>( "bubble_size_effect",
                            activity_bubble_effect::none );
    result.time_skip_ = jo.get_bool( "time_skip",
                                     result.bubble_effect_ == activity_bubble_effect::idle );
    if( jo.has_member( "complex_moves" ) ) {
        result.complex_moves_ = true;
        auto c_moves = jo.get_object( "complex_moves" );
        if( c_moves.has_member( "total_interrupts" ) ) {
            result.has_interrupts_ = true;
            auto res = c_moves.get_int( "total_interrupts" );
            if( res < INT16_MIN || INT16_MAX < res ) {
                debugmsg( "total_interrupts should be in range [%1,%2]", INT16_MIN, INT16_MAX );
            } else {
                result.total_speed_interrupts_ = res;
            }
        }
        result.bench_affected_ = c_moves.get_bool( "bench", false );
        result.vision_affected_ = c_moves.get_bool( "vision", false );
        result.speed_affected_ = c_moves.get_bool( "speed", false );
        result.morale_affected_ = c_moves.get_bool( "morale", false );

        int jvalue = c_moves.get_int( "max_assistants", 0 );
        if( jvalue >= 0 || jvalue > 32 ) {
            result.max_assistants_ = jvalue;
        } else {
            debugmsg( "Forbidden value of max_assistants - %s. Value sould be between 0 and 32", jvalue );
        }

        c_moves.allow_omitted_members();
        if( c_moves.has_bool( "skills" ) ) {
            assign( c_moves, "skills", result.skill_affected_, false );
        } else if( c_moves.has_array( "skills" ) ) {
            result.skill_affected_ = true;
            for( JsonArray skillobj : c_moves.get_array( "skills" ) ) {
                std::string skill_s = skillobj.get_string( 0 );
                auto skill = skill_id( skill_s );
                float mod = 1.0f;
                int threshold = 0;
                if( skillobj.size() > 1 ) {
                    mod = skillobj.get_float( 1 );
                }
                if( skillobj.size() > 2 ) {
                    threshold = skillobj.get_int( 2 );
                }
                result.skills.emplace_back(
                    activity_req<skill_id>( skill, mod, threshold )
                );
            }
        }

        if( c_moves.has_bool( "qualities" ) ) {
            assign( c_moves, "qualities", result.tools_affected_, false );
        } else if( c_moves.has_array( "qualities" ) ) {
            result.tools_affected_ = true;
            for( JsonArray q_obj : c_moves.get_array( "qualities" ) ) {
                std::string quality_s = q_obj.get_string( 0 );
                auto quality = quality_id( quality_s );
                int mod = 10;
                int threshold = 0;
                if( q_obj.size() > 1 ) {
                    mod = q_obj.get_float( 1 );
                }
                if( q_obj.size() > 2 ) {
                    threshold = q_obj.get_int( 2 );
                }
                result.qualities.emplace_back(
                    activity_req<quality_id>( quality, mod, threshold )
                );
            }
        }

        if( c_moves.has_bool( "stats" ) ) {
            assign( c_moves, "stats", result.stats_affected_, false );
        } else if( c_moves.has_array( "stats" ) ) {
            result.stats_affected_ = true;
            for( JsonArray stat_obj : c_moves.get_array( "stats" ) ) {
                auto stat = io::string_to_enum_fallback( stat_obj.get_string( 0 ), character_stat::DUMMY_STAT );
                if( stat == character_stat::DUMMY_STAT ) {
                    debugmsg( "Unknown stat %s", stat_obj.get_string( 0 ) );
                } else {
                    float mod = 1.0f;
                    int threshold = 8;
                    if( stat_obj.size() > 1 ) {
                        mod = stat_obj.get_float( 1 );
                    }
                    if( stat_obj.size() > 2 ) {
                        threshold = stat_obj.get_int( 2 );
                    }
                    result.stats.emplace_back(
                        activity_req<character_stat>( stat, mod, threshold )
                    );
                }

            }
        }
    }

    if( jo.has_member( "interrupts" ) ) {
        result.has_interrupts_ = true;
        auto interrupts = jo.get_object( "interrupts" );
        assign( interrupts, "morale", result.morale_interrupts_, false );
        auto vision = interrupts.get_string( "vision" );
        if( !vision.empty() ) {
            result.vision_interrupts_ = character_funcs::Vision::parse( vision );
        }
    }

    if( activity_type_all.contains( result.id_ ) ) {
        debugmsg( "Redefinition of %s", result.id_.c_str() );
    } else {
        activity_type_all.insert( { result.id_, result } );
    }
}

void activity_type::check_consistency()
{
    for( const auto &pair : activity_type_all ) {
        if( pair.second.verb_.empty() ) {
            debugmsg( "%s doesn't have a verb", pair.first.c_str() );
        }
        const bool has_actor = activity_actors::deserialize_functions.contains( pair.second.id_ );
        const bool has_turn_func = activity_handlers::do_turn_functions.contains( pair.second.id_ );

        if( pair.second.special_ && !( has_turn_func || has_actor ) ) {
            debugmsg( "%s needs a do_turn function or activity actor if it expects a special behaviour.",
                      pair.second.id_.c_str() );
        }
        for( auto &skill : pair.second.skills )
            if( !skill.req.is_valid() ) {
                debugmsg( "Unknown skill id %s", skill.req.str() );
            }

        for( auto &quality : pair.second.qualities )
            if( !quality.req.is_valid() ) {
                debugmsg( "Unknown quality id %s", quality.req.str() );
            }
    }

    for( const auto &pair : activity_handlers::do_turn_functions ) {
        if( !activity_type_all.contains( pair.first ) ) {
            debugmsg( "The do_turn function %s doesn't correspond to a valid activity_type.",
                      pair.first.c_str() );
        }
    }

    for( const auto &pair : activity_handlers::finish_functions ) {
        if( !activity_type_all.contains( pair.first ) ) {
            debugmsg( "The finish_function %s doesn't correspond to a valid activity_type",
                      pair.first.c_str() );
        }
    }
}

void activity_type::call_do_turn( player_activity *act, player *p ) const
{
    const auto &pair = activity_handlers::do_turn_functions.find( id_ );
    if( pair != activity_handlers::do_turn_functions.end() ) {
        pair->second( act, p );
    }
}

bool activity_type::call_finish( player_activity *act, player *p ) const
{
    const auto &pair = activity_handlers::finish_functions.find( id_ );
    if( pair != activity_handlers::finish_functions.end() ) {
        pair->second( act, p );
        // kill activity sounds at finish
        sfx::end_activity_sounds();
        if( !act->get_tools().empty() ) {
            auto &tool = *act->get_tools().front();
            if( tool.has_flag( flag_TEMPORARY_ITEM ) ) {
                g->remove_fake_item( &tool );
            }
        }
        return true;
    }
    return false;
}

ret_val<bool> activity_type::check_interrupts( const Character &who,
        const activity_speed *speed ) const
{
    //Check if activity type is interruptable by certain conditions at all
    if( !has_interrupts_ ) {
        return ret_val<bool>::make_failure();
    }

    //Check if vision modifier is below expected level
    //Bigger number -> worse vision
    if( vision_interrupts_ &&
        character_funcs::fine_detail_vision_mod( who ) > *vision_interrupts_ ) {
        return ret_val<bool>::make_success(
                   string_format(
                       _( "Can no longer see well enough for %s." ),
                       verb_ ) );
    }

    //Check if morale is above expected level
    if( morale_interrupts_ && who.get_morale_level() < *morale_interrupts_ ) {
        return ret_val<bool>::make_success(
                   string_format(
                       _( "Morale is too low for %s." ),
                       verb_ ) );
    }

    //Check if total speed is above expected level
    if( speed && total_speed_interrupts_ &&
        std::roundf( speed->total() * 100.0f ) < *total_speed_interrupts_ ) {
        return ret_val<bool>::make_success(
                   string_format(
                       _( "Too frustrated to do %s and just give up." ),
                       verb_ ) );
    }

    //Everything is fine
    return ret_val<bool>::make_failure();
}
void activity_type::reset()
{
    activity_type_all.clear();
}

std::string activity_type::stop_phrase() const
{
    return string_format( _( "Stop %s?" ), verb_ );
}
