#include "catalua_bindings.h"

#include "action.h"
#include "artifact.h"
#include "game/bodypart.h"
#include "calendar.h"
#if defined(TILES)
#include "cata_tiles.h"
#endif
#include "catalua.h"
#include "catalua_bindings_utils.h"
#include "catalua/catalua_log.h"
#include "catalua_luna.h"
#include "catalua_luna_doc.h"
#include "character.h"
#include "creature.h"
#include "game/damage.h"
#include "distribution_grid.h"
#include "utils/enum_conversions.h"
#include "enums.h"
#include "game.h"
#include "hsv_color.h"
#include "itype.h"
#include "math/line.h"
#include "map/field_type.h"
#include "map/map.h"
#include "martialarts.h"
#include "item/material.h"
#include "game/mission.h"
#include "game/monfaction.h"
#include "monster.h"
#include "mtype.h"
#include "name.h"
#include "npc.h"
#include "player.h"
#include "rng.h"
#include "skill.h"
#include "sounds.h"
#include "translations.h"
#include "trap.h"
#include "type_id.h"
#include "units/sound.h"
#include "units_angle.h"
#include "units_energy.h"
#include "units_mass.h"
#include "units_temperature.h"
#include "units_volume.h"
#include "item/vitamin.h"

#include <chrono>
#include <cstdint>
#include <ctime>

std::vector<std::string> luna::detail::current_comment;

std::string cata::detail::fmt_lua_va( sol::variadic_args va )
{
    lua_State *L = va.lua_state();
    sol::state_view lua( L );

    std::string msg;
    for( auto it : va ) {
        msg += lua["tostring"]( it );
    }

    return msg;
}

void cata::detail::reg_units( sol::state &lua )
{
    {
        sol::usertype<units::angle> ut =
            luna::new_usertype<units::angle>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set_fx( ut, "from_radians", &units::from_radians<double> );
        luna::set_fx( ut, "to_radians", &units::to_radians );
        luna::set_fx( ut, "from_degrees", &units::from_degrees<double> );
        luna::set_fx( ut, "to_degrees", &units::to_degrees );
        luna::set_fx( ut, "from_arcmin", &units::from_arcmin<double> );
        luna::set_fx( ut, "to_arcmin", &units::to_arcmin );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::angle::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::angle::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::angle::operator<= );
    }
    {
        sol::usertype<units::energy> ut =
            luna::new_usertype<units::energy>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set_fx( ut, "from_joule", &units::from_joule<int> );
        luna::set_fx( ut, "to_joule", &units::to_joule<int> );
        luna::set_fx( ut, "from_kilojoule", &units::from_kilojoule<int> );
        luna::set_fx( ut, "to_kilojoule", &units::to_kilojoule<int> );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::energy::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::energy::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::energy::operator<= );
    }
    {
        sol::usertype<units::mass> ut =
            luna::new_usertype<units::mass>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set_fx( ut, "from_milligram", &units::from_milligram<std::int64_t> );
        luna::set_fx( ut, "to_milligram", &units::to_milligram<std::int64_t> );
        luna::set_fx( ut, "from_gram", &units::from_gram<std::int64_t> );
        luna::set_fx( ut, "to_gram", &units::to_gram<std::int64_t> );
        luna::set_fx( ut, "from_kilogram", &units::from_kilogram<std::int64_t> );
        luna::set_fx( ut, "to_kilogram", &units::to_kilogram<std::int64_t> );
        luna::set_fx( ut, "from_newton", &units::from_newton<std::int64_t> );
        luna::set_fx( ut, "to_newton", &units::to_newton<std::int64_t> );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::mass::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::mass::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::mass::operator<= );
    }
    {
        sol::usertype<units::volume> ut =
            luna::new_usertype<units::volume>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set_fx( ut, "from_milliliter", &units::from_milliliter<std::int64_t> );
        luna::set_fx( ut, "from_liter", &units::from_liter<std::int64_t> );
        luna::set_fx( ut, "to_milliliter", &units::to_milliliter<std::int64_t> );
        luna::set_fx( ut, "to_liter", &units::to_liter );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::volume::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::volume::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::volume::operator<= );
    }
    {
        auto ut = luna::new_usertype<units::sound>(
                      lua,
                      luna::no_bases,
                      luna::no_constructor
                  );

        luna::set_fx( ut, "from_decibel", &units::from_decibel<int> );
        luna::set_fx( ut, "to_decibel", &units::to_decibel<int> );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::sound::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::sound::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::sound::operator<= );
    }
    {
        auto ut = luna::new_usertype<units::temperature>(
                      lua,
                      luna::no_bases,
                      luna::no_constructor
                  );

        luna::set_fx( ut, "from_celsius",
                      []( const double value ) -> units::temperature { return units::from_celsius( value ); } );
        luna::set_fx( ut, "to_celsius",
                      []( const units::temperature & value ) -> double { return units::to_celsius<double>( value ); } );
        luna::set_fx( ut, "from_fahrenheit",
                      []( const double value ) -> units::temperature { return units::from_fahrenheit( value ); } );
        luna::set_fx( ut, "to_fahrenheit",
                      []( const units::temperature & value ) -> double { return units::to_fahrenheit<double>( value ); } );
        luna::set_fx( ut, "from_kelvin", []( const double value ) -> units::temperature {
            return units::from_millidegree_celsius( ( value - 273.15 ) * 1000 );
        } );
        luna::set_fx( ut, "to_kelvin",
                      []( const units::temperature & value ) -> double { return units::to_kelvins<double>( value ); } );

        luna::set_fx( ut, sol::meta_function::equal_to, &units::temperature::operator== );
        luna::set_fx( ut, sol::meta_function::less_than, &units::temperature::operator< );
        luna::set_fx( ut, sol::meta_function::less_than_or_equal_to, &units::temperature::operator<= );
    }
}

void cata::detail::reg_skill_level_map( sol::state &lua )
{
    {
        sol::usertype<SkillLevel> ut =
            luna::new_usertype<SkillLevel>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set_fx( ut, "is_training", &SkillLevel::isTraining );
        luna::set_fx( ut, "level", sol::resolve<int() const>( &SkillLevel::level ) );
        luna::set_fx( ut, "highest_level", &SkillLevel::highestLevel );
        luna::set_fx( ut, "train", &SkillLevel::train );
        luna::set_fx( ut, "can_train", &SkillLevel::can_train );
    }
    {
        sol::usertype<SkillLevelMap> ut =
            luna::new_usertype<SkillLevelMap>(
                lua,
                luna::bases<std::map<skill_id, SkillLevel >> (),
                luna::no_constructor
            );
        luna::set_fx( ut, "mod_skill_level", &SkillLevelMap::mod_skill_level );
        luna::set_fx( ut, "get_skill_level",
                      sol::resolve<int( const skill_id & ) const>
                      ( &SkillLevelMap::get_skill_level ) );
        luna::set_fx( ut, "get_skill_level_object",
                      sol::resolve<SkillLevel &( const skill_id & )>
                      ( &SkillLevelMap::get_skill_level_object ) );
    }
}

void cata::detail::reg_damage_instance( sol::state &lua )
{
#define UT_CLASS damage_unit
    {
        DOC( "Represents a damage amount" );
        DOC( "Constructors are:" );
        DOC( "new()" );
        DOC( "new(damageType, amount, armorPen, remainingArmorMultiplier, damageMultiplier)" );
        sol::usertype<UT_CLASS> ut =
        luna::new_usertype<UT_CLASS>(
            lua,
            luna::no_bases,
            luna::constructors <
            UT_CLASS( damage_type, float, float, float, float )
            > ()
        );

        SET_MEMB( type );
        SET_MEMB( amount );
        SET_MEMB( res_pen );
        SET_MEMB( res_mult );
        SET_MEMB( damage_multiplier );

        luna::set_fx( ut, sol::meta_function::equal_to, &UT_CLASS::operator== );

    }
#undef UT_CLASS // #define UT_CLASS damage_unit
#define UT_CLASS damage_instance
    {
        DOC( "Represents a bunch of damage amounts" );
        DOC( "Constructors are:" );
        DOC( "new(damageType, amount, armorPen, remainingArmorMultiplier, damageMultiplier)" );
        sol::usertype<UT_CLASS> ut =
        luna::new_usertype<UT_CLASS>(
            lua,
            luna::no_bases,
            luna::constructors <
            UT_CLASS(),
            UT_CLASS( damage_type, float, float, float, float )
            > ()
        );

        SET_MEMB( damage_units );

        SET_FX( mult_damage );
        SET_FX( type_damage );
        SET_FX( total_damage );
        SET_FX( clear );
        SET_FX( empty );
        SET_FX( add_damage );
        SET_FX_T( add, void( const damage_unit & ) );

        luna::set_fx( ut, sol::meta_function::equal_to, &UT_CLASS::operator== );
    }
#undef UT_CLASS // #define UT_CLASS damage_instance
#define UT_CLASS dealt_damage_instance
    {
        DOC( "Represents the final dealt damage" );
        sol::usertype<UT_CLASS> ut =
        luna::new_usertype<UT_CLASS>(
            lua,
            luna::no_bases,
            luna::no_constructor
        );

        SET_MEMB( dealt_dams );
        SET_MEMB( bp_hit );

        SET_FX( type_damage );
        SET_FX( total_damage );
    }
#undef UT_CLASS // #define UT_CLASS dealt_damage_instance
}

void cata::detail::reg_technique( sol::state &lua )
{
    {
        sol::usertype<ma_technique> ut =
            luna::new_usertype<ma_technique>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set( ut, "name", &ma_technique::name );
        luna::set_fx( ut, "get_description", &ma_technique::get_description );
        luna::set( ut, "avatar_message", &ma_technique::avatar_message );
        luna::set( ut, "npc_message", &ma_technique::npc_message );
        luna::set( ut, "defensive", &ma_technique::defensive );
        luna::set( ut, "side_switch", &ma_technique::side_switch );
        luna::set( ut, "down_dur", &ma_technique::down_dur );
        luna::set( ut, "stun_dur", &ma_technique::stun_dur );
        luna::set( ut, "knockback_dist", &ma_technique::knockback_dist );
        luna::set( ut, "knockback_spread", &ma_technique::knockback_spread );
        luna::set( ut, "powerful_knockback", &ma_technique::powerful_knockback );
        luna::set( ut, "controlled_knockback", &ma_technique::controlled_knockback );
        luna::set( ut, "crit_tec", &ma_technique::crit_tec );
        luna::set( ut, "crit_ok", &ma_technique::crit_ok );
        luna::set( ut, "knockback_follow", &ma_technique::knockback_follow );
        luna::set( ut,  "disarms", &ma_technique::disarms );
        luna::set( ut,  "take_weapon", &ma_technique::take_weapon );
        luna::set( ut,  "dodge_counter", &ma_technique::dodge_counter );
        luna::set( ut,  "block_counter", &ma_technique::block_counter );
        luna::set( ut,  "miss_recovery", &ma_technique::miss_recovery );
        luna::set( ut,  "grab_break", &ma_technique::grab_break );
        luna::set( ut,  "force_unarmed", &ma_technique::force_unarmed );

    }
}

void cata::detail::reg_constants( sol::state &lua )
{
    DOC( "Various game constants" );
    luna::userlib lib = luna::begin_lib( lua, "const" );

    luna::set( lib, "OM_OMT_SIZE", OMAPX );
    luna::set( lib, "OM_SM_SIZE", OMAPX * 2 );
    luna::set( lib, "OM_MS_SIZE", OMAPX * 2 * SEEX );
    luna::set( lib, "OMT_SM_SIZE", 2 );
    luna::set( lib, "OMT_MS_SIZE", SEEX * 2 );
    luna::set( lib, "SM_MS_SIZE", SEEX );

    luna::finalize_lib( lib );
}

static void lua_log_info_impl( sol::variadic_args va )
{
    std::string msg = cata::detail::fmt_lua_va( va );

    DebugLog( DL::Info, DC::Lua ) << msg;
    cata::get_lua_log_instance().add( cata::LuaLogLevel::Info, std::move( msg ) );
}

static void lua_log_warn_impl( sol::variadic_args va )
{
    std::string msg = cata::detail::fmt_lua_va( va );

    DebugLog( DL::Warn, DC::Lua ) << msg;
    cata::get_lua_log_instance().add( cata::LuaLogLevel::Warn, std::move( msg ) );
}

static void lua_log_error_impl( sol::variadic_args va )
{
    std::string msg = cata::detail::fmt_lua_va( va );

    DebugLog( DL::Error, DC::Lua ) << msg;
    cata::get_lua_log_instance().add( cata::LuaLogLevel::Error, std::move( msg ) );
}

static void lua_debugmsg_impl( sol::variadic_args va )
{
    std::string msg = cata::detail::fmt_lua_va( va );

    debugmsg( "%s", msg );
    cata::get_lua_log_instance().add( cata::LuaLogLevel::DebugMsg, std::move( msg ) );
}

void cata::detail::reg_debug_api( sol::state &lua )
{
    DOC( "Debugging and logging API." );
    luna::userlib lib = luna::begin_lib( lua, "gdebug" );

    luna::set_fx( lib, "log_info", &lua_log_info_impl );
    luna::set_fx( lib, "log_warn", &lua_log_warn_impl );
    luna::set_fx( lib, "log_error", &lua_log_error_impl );
    luna::set_fx( lib, "debugmsg", &lua_debugmsg_impl );
    luna::set_fx( lib, "clear_lua_log", []() { cata::get_lua_log_instance().clear(); } );
    luna::set_fx( lib, "set_log_capacity", []( int v ) { cata::get_lua_log_instance().set_log_capacity( v ); } );
    luna::set_fx( lib, "reload_lua_code", &cata::reload_lua_code );
    luna::set_fx( lib, "save_game", []() -> bool { return g->save( false ); } );

    luna::finalize_lib( lib );
}

static tm *local_time_impl()
{
    const time_t timestamp = time( nullptr );
    return localtime( &timestamp );
}

// This is from weather.cpp, but requires calandar.h.
// I don't want to include that here since that's fairly awkward.
static const std::array<std::string, 7> weekday_names = { {
        translate_marker( "Sunday" ), translate_marker( "Monday" ),
        translate_marker( "Tuesday" ), translate_marker( "Wednesday" ),
        translate_marker( "Thursday" ), translate_marker( "Friday" ),
        translate_marker( "Saturday" )
    }
};

void cata::detail::reg_date_time_api( sol::state &lua )
{
    DOC( "System date and time API." );
    luna::userlib lib = luna::begin_lib( lua, "date_time" ) ;

    luna::set_fx( lib, "year", []() { return local_time_impl()->tm_year + 1900; } );
    // It makes sense to start month at 1, not 0
    luna::set_fx( lib, "month", []() { return local_time_impl()->tm_mon + 1; } );
    DOC( "Days since Saturday." );
    luna::set_fx( lib, "weekday", []() { return local_time_impl()->tm_wday; } );
    luna::set_fx( lib, "weekday_str", []() { return weekday_names[local_time_impl()->tm_wday]; } );
    luna::set_fx( lib, "day", []() { return local_time_impl()->tm_mday; } );
    // Hour is different, since digital clocks wrap around at 24
    DOC( "0 -> 23" );
    luna::set_fx( lib, "hour", []() { return local_time_impl()->tm_hour; } );
    luna::set_fx( lib, "minute", []() { return local_time_impl()->tm_min; } );
    luna::set_fx( lib, "second", []() { return local_time_impl()->tm_sec; } );
    luna::set_fx( lib, "millisecond", []() -> int {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        return std::chrono::duration_cast<std::chrono::milliseconds>( now ).count() % 1000;
    } );

    luna::finalize_lib( lib );
}

void cata::detail::override_default_print( sol::state &lua )
{
    lua.globals()["print"] = &lua_log_info_impl;
}

void cata::detail::forbid_unsafe_functions( sol::state &lua )
{
    auto g = lua.globals();
    g["dofile"] = sol::nil;
    g["loadfile"] = sol::nil;
    g["load"] = sol::nil;
    g["loadstring"] = sol::nil;
}

// We have to alias the function here because VS compiler
// confuses namespaces 'detail' and 'cata::detail'
const auto &gettext_raw = sol::resolve<const char *( const char * )>
                          ( &detail::_translate_internal );

void cata::detail::reg_locale_api( sol::state &lua )
{
    DOC( "Localization API." );
    luna::userlib lib = luna::begin_lib( lua, "locale" );

    DOC( "Expects english source string, returns translated string." );
    luna::set_fx( lib, "gettext", gettext_raw );
    DOC( "First is english singular string, second is english plural string. Number is amount to translate for." );
    luna::set_fx( lib, "vgettext", &vgettext );
    DOC( "First is context string. Second is english source string." );
    luna::set_fx( lib, "pgettext", &pgettext );
    DOC( "First is context string. Second is english singular string. third is english plural. Number is amount to translate for." );
    luna::set_fx( lib, "vpgettext", &vpgettext );

    luna::finalize_lib( lib );
}

template<typename E>
void reg_enum( sol::state &lua )
{
    // Sol2 has new_enum<E>(...) function, but it needs to know all value-string
    // pairs at compile time, so we can't use it with io::enum_to_string.
    //
    // As such, hack it by creating read-only table.

    luna::userenum<E> et = luna::begin_enum<E>( lua );

    using Int = std::underlying_type_t<E>;
    constexpr Int max = static_cast<Int>( enum_traits<E>::last );

    for( Int i = 0; i < max; ++i ) {
        E e = static_cast<E>( i );
        std::string key = io::enum_to_string<E>( e );
        luna::add_val( et, key, e );
    }

    luna::finalize_enum( et );
}

void cata::detail::reg_colors( sol::state &lua )
{
    // Colors are not enums, we have to do them manually
    luna::userenum<color_id> et = luna::begin_enum<color_id>( lua );

    using Int = std::underlying_type_t<color_id>;
    constexpr Int max = static_cast<Int>( color_id::num_colors );

    for( Int i = 0; i < max; ++i ) {
        color_id e = static_cast<color_id>( i );
        std::string key = get_all_colors().id_to_name( e );
        luna::add_val( et, key, e );
    }

    luna::finalize_enum( et );
    {
        sol::usertype<RGBColor> ut =
            luna::new_usertype<RGBColor>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        luna::set( ut, "name", &RGBColor::friendly_name );

        DOC( "RGB Color Getters." );
        luna::userlib lib = luna::begin_lib( lua, "rgb_colors" );

        DOC( "Get RGB Color from string" );
        luna::set_fx( lib, "try_parse", &RGBColor::try_parse );
        DOC( "Get random RGB Color from fuzzy match string" );
        luna::set_fx( lib, "get_random", &RGBColor::random_named );
        DOC( "Get RGBColor -> string mapping" );
        luna::set_fx( lib, "get_all_named_colors", &RGBColor::get_all_named_colors );

        luna::finalize_lib( lib );
    }
}

#if defined(TILES)
void cata::detail::reg_tint_color( sol::state &lua )
{
#define UT_CLASS color_tint_pair
    {
        DOC( "Color Tint Pair" );
        DOC( "Simply contains two tint configs." );
        DOC( "Can be constructed with one or two tint configs (first is bg, second is fg)." );
        DOC( "If only one tint config is given, it is used for both bg and fg." );
        sol::usertype<UT_CLASS> ut =
        luna::new_usertype<UT_CLASS>(
            lua,
            luna::no_bases,
            luna::constructors <
            UT_CLASS(),
            UT_CLASS( tint_config ),
            UT_CLASS( tint_config, tint_config )
            > ()
        );
        SET_MEMB( bg );
        SET_MEMB( fg );
    }
#undef UT_CLASS // #define UT_CLASS color_tint_pair

#define UT_CLASS tint_config
    {
        DOC( "Tint Config" );
        DOC( "Contains tinting parameters for tile rendering." );
        DOC( "Can be constructed with a color input in the same way as set_color." );
        sol::usertype<UT_CLASS> ut =
        luna::new_usertype<UT_CLASS>(
            lua,
            luna::no_bases,
            luna::constructors <
            UT_CLASS(),
            UT_CLASS( std::string ),
            UT_CLASS( color_id )
            > ()
        );

        DOC( "Sets the tint color." );
        DOC( "Accepts a string hex code or curses color name:" );
        DOC( "(#ab7f3d) | (c_red)" );
        DOC( "Or a color_id enum value." );
        luna::set_fx( ut, "set_color", []( UT_CLASS & col, const sol::object & obj )
        {
            if( obj.is<std::string>() ) {
                std::string color = obj.as<std::string>();
                col.color = SDL_Color_from_string( color );
            } else if( obj.is<color_id>() ) {
                col.color = curses_id_to_RGB( obj.as<color_id>() );
            }
        } );

        DOC( "Returns the tint color as a hex string, mostly for debugging." );
        luna::set_fx( ut, "get_hex_color", []( UT_CLASS & col )
        {
            return rgb_to_hex_string( col.color );
        } );

        DOC( "Sets the blend mode." );
        DOC( "Accepts one of: tint, overlay, multiply, additive, subtract" );
        luna::set_fx( ut, "set_blend_mode", []( UT_CLASS & col, const std::string & mode )
        {
            if( !mode.empty() ) {
                if( mode == "overlay" ) {
                    col.blend_mode = tint_blend_mode::overlay;
                } else if( mode == "multiply" ) {
                    col.blend_mode = tint_blend_mode::multiply;
                } else if( mode == "additive" ) {
                    col.blend_mode = tint_blend_mode::additive;
                } else if( mode == "subtract" ) {
                    col.blend_mode = tint_blend_mode::subtract;
                } else {
                    col.blend_mode = tint_blend_mode::tint;
                }
            };
        } );

        DOC( "Contrast, staturation, and brightness take floats as multipliers. 1.0 == no change." );
        SET_MEMB( contrast );
        SET_MEMB( saturation );
        SET_MEMB( brightness );
    }
#undef UT_CLASS // #define UT_CLASS tint_config
}
#endif

void cata::detail::reg_enums( sol::state &lua )
{
    reg_enum<action_id>( lua );
    reg_enum<add_type>( lua );
    reg_enum<Attitude>( lua );
    reg_enum<body_part>( lua );
    reg_enum<character_movemode>( lua );
    reg_enum<damage_type>( lua );
    reg_enum<direction>( lua );
    reg_enum<game_message_type>( lua );
    reg_enum<mf_attitude>( lua );
    reg_enum<m_flag>( lua );
    reg_enum<monster_attitude>( lua );
    reg_enum<creature_size>( lua );
    reg_enum<npc_attitude>( lua );
    reg_enum<npc_need>( lua );
    reg_enum<ot_match_type>( lua );
    reg_enum<sfx::channel>( lua );
    reg_enum<mission_origin>( lua );
    reg_enum<mission_goal>( lua );
    reg_enum<art_charge>( lua );
    reg_enum<art_charge_req>( lua );
    reg_enum<art_effect_active>( lua );
    reg_enum<art_effect_passive>( lua );
    reg_enum<vitamin_type>( lua );
    reg_enum<moon_phase>( lua );
}

static const auto lowercase = []( std::string t )
{
    if( !t.empty() ) {
        t.front() = std::tolower( t.front() );
    }
    return t;
};

namespace
{

auto string_search( sol::variadic_args va ) -> std::string
{
    auto flags = static_cast<nameFlags>( 0 );
    // Only 9 flags exist, so cap
    for( auto i = 0; i < std::min( static_cast<int>( va.size() ), 10 ); i++ ) {
        if( !va[i].is<std::string>() ) { continue; }
        const auto in = lowercase( va.get<std::string>( i ) );
        flags = flags | Name::usage_flag( in ) | Name::gender_flag( in );
    }
    return Name::get( flags );
}

} // namespace

void cata::detail::reg_names( sol::state &lua )
{
    luna::userlib lib = luna::begin_lib( lua, "ch_names" );
    DOC( "Generates a random full name with an optional boolean for gender." );
    DOC( "The loaded name is one of usage with optional gender." );
    DOC( "The combinations used in names files are as follows:" );
    DOC( "" );
    DOC( "Backer | (Female|Male|Unisex)" );
    DOC( "Given  | (Female|Male)        // unisex names are duplicated in each group" );
    DOC( "Family | Unisex" );
    DOC( "Nick" );
    DOC( "City" );
    DOC( "World" );
    luna::set_fx( lib, "generate", []( const sol::optional<bool> male ) -> std::string {
        if( male.has_value() ) { return Name::generate( male.value() ); }
        return Name::generate( one_in( 2 ) );
    } );
    DOC( "Generates a single name using any combination of search flags." );
    luna::set_fx( lib, "pick", []( sol::variadic_args va ) -> std::string {
        if( va.size() < 1 || !va[0].is<std::string>() ) { return std::string(); };
        return string_search( va );
    } );

    luna::finalize_lib( lib );
}

void cata::detail::reg_hooks_examples( sol::state &lua )
{
    DOC( "Documentation for hooks" );
    luna::userlib lib = luna::begin_lib( lua, "hooks" );

    DOC( "Called when game is about to save." );
    luna::set_fx( lib, "on_game_save", []() {} );

    DOC( "Called right after game has loaded." );
    luna::set_fx( lib, "on_game_load", []() {} );

    DOC( "Called when the game has first started." );
    luna::set_fx( lib, "on_game_started", []() {} );

    DOC( "Called when the weather has changed.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `weather_id` (string): Current weather ID  " );
    DOC( "* `old_weather_id` (string): Previous weather ID  " );
    DOC( "* `temperature` (float): Current temperature in Celsius  " );
    DOC( "* `temperature_f` (float): Current temperature in Fahrenheit  " );
    DOC( "* `windspeed` (float): Wind speed in km/h  " );
    DOC( "* `winddirection` (integer): Wind direction in degrees  " );
    DOC( "* `humidity` (float): Humidity percentage  " );
    DOC( "* `pressure` (float): Atmospheric pressure  " );
    DOC( "* `is_sheltered` (boolean): Whether player is sheltered  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_weather_changed", []( const sol::table & ) {} );

    DOC( "Called every 5 minutes when weather data is updated.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `weather_id` (string): Current weather ID  " );
    DOC( "* `temperature` (float): Current temperature in Celsius  " );
    DOC( "* `temperature_f` (float): Current temperature in Fahrenheit  " );
    DOC( "* `windspeed` (float): Wind speed in km/h  " );
    DOC( "* `winddirection` (integer): Wind direction in degrees  " );
    DOC( "* `humidity` (float): Humidity percentage  " );
    DOC( "* `pressure` (float): Atmospheric pressure  " );
    DOC( "* `is_sheltered` (boolean): Whether player is sheltered  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_weather_updated", []( const sol::table & ) {} );

    DOC( "Called when the player tries to interact with an NPC.  " );
    DOC( "Return false to prevent the npc interaction menu from appearing.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC being interacted with  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_try_npc_interaction", []( const sol::table & ) {} );

    DOC( "Called when the player interacts with an NPC.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC being interacted with  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_npc_interaction", []( const sol::table & ) {} );

    DOC( "Called when the player tries to interact with a monster.  " );
    DOC( "Return false to prevent monster interaction actions from running.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster): The monster being interacted with  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_try_monster_interaction", []( const sol::table & ) {} );

    DOC( "Called when building the examine menu of a pet monster.  " );
    DOC( "Return an array of tables with `menu_id` (string) and `menu_label` (string) to add menu entries.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `avatar` (Avatar)  " );
    DOC( "* `monster` (Monster)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_get_examine_menu_entries", []( const sol::table & ) {} );

    DOC( "Called when an entry is selected in the examine menu of a pet monster.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `avatar` (Avatar)  " );
    DOC( "* `monster` (Monster)  " );
    DOC( "* `entry` (string): The selected entry id, either built-in or a `menu_id` added by `on_monster_get_examine_menu_entries`  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_examine_menu_entry", []( const sol::table & ) {} );

    DOC( "Called when a monster is tamed by a character.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `avatar` (Character): The character who tamed the monster  " );
    DOC( "* `monster` (Monster)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_tame", []( const sol::table & ) {} );

    DOC( "Called when the player swaps control to an npc.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC being controlled.  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_control_npc", []( const sol::table & ) {} );

    DOC( "Called just before the dialogue window opens and the first topic is chosen.  " );
    DOC( "Return a new talk_topic id to add it as the next topic.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC speaking  " );
    DOC( "* `next_topic` (string): The topic that will be shown first  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_dialogue_start", []( const sol::table & ) {} );

    DOC( "Called when a dialogue option is selected.  " );
    DOC( "Return a new talk_topic id to add it as the next topic.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC speaking  " );
    DOC( "* `next_topic` (string): The topic that was selected  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_dialogue_option", []( const sol::table & ) {} );

    DOC( "Called when the dialogue window closes.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (NPC): The NPC speaking  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_dialogue_end", []( const sol::table & ) {} );

    DOC( "Called when a character or monster successfully dodges.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `source` (Creature)  " );
    DOC( "* `difficulty` (integer)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_dodged", []( const sol::table & ) {} );

    DOC( "Called when a character successfully blocks.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `source` (Creature)  " );
    DOC( "* `bodypart_id` (BodyPartTypeId)  " );
    DOC( "* `damage_instance` (DamageInstance)  " );
    DOC( "* `damage_blocked` (float)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_blocked", []( const sol::table & ) {} );

    DOC( "Called when a character has performed a technique.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `technique` (MartialArtsTechniqueRaw)  " );
    DOC( "* `target` (Creature)  " );
    DOC( "* `damage_instance` (DamageInstance)  " );
    DOC( "* `move_cost` (integer)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_performed_technique", []( const sol::table & ) {} );

    DOC( "Called after a character or monster has attacked in melee.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `target` (Creature)  " );
    DOC( "* `success` (bool)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_melee_attacked", []( const sol::table & ) {} );

    DOC( "Called after a character has attacked a creature in melee or hit it with a projectile.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `target` (Creature)  " );
    DOC( "* `success` (bool)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_attacked_by_character", []( const sol::table & ) {} );

    DOC( "Called every turn for each active creature, before it acts.  " );
    DOC( "This is the base hook; `on_monster_do_turn` and `on_npc_do_turn` also trigger this.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `creature` (Creature)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_do_turn", []( const sol::table & ) {} );

    DOC( "Called every turn for each active monster, before it acts.  " );
    DOC( "Also triggers `on_creature_do_turn`.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_do_turn", []( const sol::table & ) {} );

    DOC( "Called every turn for each simulated NPC, before it acts.  " );
    DOC( "Also triggers `on_creature_do_turn`.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (Npc)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_npc_do_turn", []( const sol::table & ) {} );

    DOC( "Called when the player attempts to move.  " );
    DOC( "All registered callbacks run; if any returns false, movement is blocked.  " );
    DOC( "Return false to block the move.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `player` (Player)  " );
    DOC( "* `from` (TripointBubMs)  " );
    DOC( "* `to` (TripointBubMs)  " );
    DOC( "* `movement_mode` (CharacterMoveMode)  " );
    DOC( "* `via_ramp` (bool)  " );
    DOC( "* `mounted` (bool)  " );
    DOC( "* `mount` (Creature, if mounted)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_player_try_move", []( const sol::table & ) {} );

    DOC( "Called when an NPC attempts to move.  " );
    DOC( "All registered callbacks run; if any returns false, movement is blocked.  " );
    DOC( "Return false to block the move.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (Npc)  " );
    DOC( "* `from` (TripointBubMs)  " );
    DOC( "* `to` (TripointBubMs)  " );
    DOC( "* `movement_mode` (CharacterMoveMode)  " );
    DOC( "* `via_ramp` (bool)  " );
    DOC( "* `mounted` (bool)  " );
    DOC( "* `mount` (Creature, if mounted)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_npc_try_move", []( const sol::table & ) {} );

    DOC( "Called when a monster attempts to move.  " );
    DOC( "All registered callbacks run; if any returns false, movement is blocked.  " );
    DOC( "Return false to block the move.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster)  " );
    DOC( "* `from` (TripointBubMs)  " );
    DOC( "* `to` (TripointBubMs)  " );
    DOC( "* `force` (bool): If the monster move call was forced  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_try_move", []( const sol::table & ) {} );

    DOC( "Called before a monster upgrades into another type over time.  " );
    DOC( "Return false to deny it. The upgrade stays due and is tried again later.  " );
    DOC( "Return a table with an `into` field (MonsterTypeId) to pick another type.  " );
    DOC( "One catch-up can upgrade a monster several times, with one call per step.  " );
    DOC( "Not called for monsters that monster groups spawn already evolved.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster)  " );
    DOC( "* `from` (MonsterTypeId)  " );
    DOC( "* `into` (MonsterTypeId): The type the game picked  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_try_evolve", []( const sol::table & ) {} );

    DOC( "Called before the player uses elevator controls.  " );
    DOC( "All registered callbacks run; if any returns false, elevator use is blocked.  " );
    DOC( "Return false to block elevator use.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `player` (Player)  " );
    DOC( "* `pos` (TripointBubMs)  " );
    DOC( "* `om_terrain` (string)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_elevator_try_use", []( const sol::table & ) {} );

    DOC( "Called after on_player_try_move or on_npc_try_move regardless of whether the specific hook vetoed.  " );
    DOC( "All registered callbacks run; if any returns false, movement is blocked.  " );
    DOC( "Return false to block the move.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `from` (TripointBubMs)  " );
    DOC( "* `to` (TripointBubMs)  " );
    DOC( "* `movement_mode` (CharacterMoveMode)  " );
    DOC( "* `via_ramp` (bool)  " );
    DOC( "* `mounted` (bool)  " );
    DOC( "* `mount` (Creature, if mounted)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_try_move", []( const sol::table & ) {} );

    DOC( "Called when character stat gets reset.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `character` (Character)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_reset_stats", []( const sol::table & ) {} );

    DOC( "Called when a character wakes up from sleep.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_wake_up", []( const sol::table & ) {} );

    DOC( "Called when a character tries to wear an item.  " );
    DOC( "Return false to block wearing the item.  " );
    DOC( "Set `params.results.allowed = false` and `params.results.message` (string), then return `params.results` to block it with a custom message.  " );
    DOC( "Once a callback blocks, the remaining callbacks registered to this hook are not called.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `who` (Character)  " );
    DOC( "* `item` (Item)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_try_wear", []( const sol::table & ) {} );

    DOC( "Called when a character tries to take off a worn item.  " );
    DOC( "Return false to block taking off the item.  " );
    DOC( "Set `params.results.allowed = false` and `params.results.message` (string), then return `params.results` to block it with a custom message.  " );
    DOC( "Once a callback blocks, the remaining callbacks registered to this hook are not called.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `who` (Character)  " );
    DOC( "* `item` (Item)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_try_takeoff", []( const sol::table & ) {} );

    DOC( "Called after a character has put on an item.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `who` (Character)  " );
    DOC( "* `item` (Item)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_item_wear", []( const sol::table & ) {} );

    DOC( "Called after a character has taken off an item.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `who` (Character)  " );
    DOC( "* `item` (Item)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_item_takeoff", []( const sol::table & ) {} );

    DOC( "Called when a craft is completed, and when the crafting menu builds a preview of the result.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `crafter` (Character)  " );
    DOC( "* `craft` (Item, nil in the crafting menu): The in-progress craft item  " );
    DOC( "* `item` (Item): The resulting item, or its contents if the result is a container  " );
    DOC( "* `recipe` (RecipeRaw)  " );
    DOC( "* `batch_size` (int)  " );
    DOC( "* `hot_result` (bool): True if the result is food and the recipe requires a heating tool (e.g. `surface_heat`)  " );
    DOC( "* `dehydrated_result` (bool): True if the result is food and the recipe requires a dehydrator or a charcoal smoker  " );
    DOC( "* `crafting_menu` (bool): True if called for the crafting menu preview  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_craft_result", []( const sol::table & ) {} );

    DOC( "Called when the player tries to cast a spell, before the casting activity starts.  " );
    DOC( "Return false to block casting.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Avatar)  " );
    DOC( "* `spell` (Spell)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_spell_try_cast", []( const sol::table & ) {} );

    DOC( "Called after a spell has been cast.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `spell` (Spell)  " );
    DOC( "* `target_pos` (TripointBubMs)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_spell_cast", []( const sol::table & ) {} );

    DOC( "Called when a skill is confirmed on the character display (`@`) skill tab.  " );
    DOC( "Set `params.results.handled = true` to prevent the default training toggle.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `character` (Character)  " );
    DOC( "* `skill` (SkillId)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_display_skill_action", []( const sol::table & ) {} );

    DOC( "Called when drawing skill info on the character display (`@`) skill tab.  " );
    DOC( "Set `params.results.text` to append text below the regular skill description.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `character` (Character)  " );
    DOC( "* `skill` (SkillId)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_display_skill_info", []( const sol::table & ) {} );

    DOC( "Called when character gets the effect which has `EFFECT_LUA_ON_ADDED` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_effect_added", []( const sol::table & ) {} );

    DOC( "Called when character is on the effect which has `EFFECT_LUA_ON_TICK` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `character` (Character)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_effect", []( const sol::table & ) {} );

    DOC( "Called when character loses the effect which has `EFFECT_LUA_ON_REMOVED` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `character` (Character)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_effect_removed", []( const sol::table & ) {} );

    DOC( "Called when a character is dead.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `char` (Character)  " );
    DOC( "* `killer` (Creature)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_character_death", []( const sol::table & ) {} );

    DOC( "Called when shot(s) is fired from a gun.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `shooter` (Character)  " );
    DOC( "* `target_pos` (TripointBubMs)  " );
    DOC( "* `shots` (int)  " );
    DOC( "* `gun` (item)  " );
    DOC( "* `ammo` (item): For `RELOAD_AND_SHOOT` guns like a bow. On the others, it returns `nil` value.  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_shoot", []( const sol::table & ) {} );

    DOC( "Called when an item is thrown.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `thrower` (Character)  " );
    DOC( "* `target_pos` (TripointBubMs)  " );
    DOC( "* `throw_from_pos` (TripointBubMs)  " );
    DOC( "* `thrown` (item)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_throw", []( const sol::table & ) {} );

    DOC( "Called when monster gets the effect which has `EFFECT_LUA_ON_ADDED` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mon` (Monster)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mon_effect_added", []( const sol::table & ) {} );

    DOC( "Called when character is on the effect which has `EFFECT_LUA_ON_TICK` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mon` (Monster)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mon_effect", []( const sol::table & ) {} );

    DOC( "Called when monster loses the effect which has `EFFECT_LUA_ON_REMOVED` flag.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mon` (Monster)  " );
    DOC( "* `effect` (Effect)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mon_effect_removed", []( const sol::table & ) {} );

    DOC( "Called when a monster is dead.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mon` (Monster)  " );
    DOC( "* `killer` (Creature)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mon_death", []( const sol::table & ) {} );

    DOC( "Called when any creature is spawned for the first time.  " );
    DOC( "This is the base hook; `on_monster_spawn` and `on_npc_spawn` also trigger this.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `creature` (Creature)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_spawn", []( const sol::table & ) {} );

    DOC( "Called when a monster is spawned for the first time.  " );
    DOC( "Also triggers `on_creature_spawn`.  " );
    DOC( "Note: monsters spawned via mapgen submap spawn points will fire this hook,  " );
    DOC( "but monsters materialized from overmap monster groups may not.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_spawn", []( const sol::table & ) {} );

    DOC( "Called when an NPC is spawned for the first time.  " );
    DOC( "Also triggers `on_creature_spawn`.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (Npc)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_npc_spawn", []( const sol::table & ) {} );

    DOC( "Called when any creature is loaded onto the active map.  " );
    DOC( "This is the base hook; `on_monster_loaded` and `on_npc_loaded` also trigger this.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `creature` (Creature)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_creature_loaded", []( const sol::table & ) {} );

    DOC( "Called when a monster is loaded onto the active map.  " );
    DOC( "Also triggers `on_creature_loaded`.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `monster` (Monster)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_monster_loaded", []( const sol::table & ) {} );

    DOC( "Called when an NPC is loaded onto the active map.  " );
    DOC( "Also triggers `on_creature_loaded`.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `npc` (Npc)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_npc_loaded", []( const sol::table & ) {} );

    DOC( "Called every in-game period.  " );
    DOC( "Not registered through `game.add_hook`; use `gapi.add_on_every_x_hook( interval, fn )` instead.  " );
    DOC( "The callback receives no arguments. Return `false` to unregister it." );
    luna::set_fx( lib, "on_every_x", []() {} );

    DOC( "Called when an explosion starts.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `pos` (TripointBubMs)  " );
    DOC( "* `damage` (int)  " );
    DOC( "* `radius` (int)  " );
    DOC( "* `fire` (bool)  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_explosion_start", []( const sol::table & ) {} );

    DOC( "Called right after mapgen has completed.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `map` (MapgenConstructor): The OMT-local mapgen surface.  " );
    DOC( "* `omt` (TripointAbsOmt): The absolute overmap terrain position.  " );
    DOC( "* `when` (TimePoint): The current time (for time-based effects).  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mapgen_postprocess", []( const sol::table & ) {} );

    DOC( "Called when checking which mapgen ids are used, during mapgen consistency checks.  " );
    DOC( "Insert mapgen ids that are only used from Lua to suppress the \"not used by anything\" error.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `results` (set of string): The mapgen ids that are in use  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_make_mapgen_factory_list", []( const sol::table & ) {} );

    DOC( "Called right after mission has started.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mission_type` (mission_type): The type of the mission.  " );
    DOC( "* `mission` (mission): The mission instance.  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mission_start", []( const sol::table & ) {} );

    DOC( "Called right after mission has ended.  " );
    DOC( "The hook receives a table with keys:  " );
    DOC( "* `mission_type` (mission_type): The type of the mission.  " );
    DOC( "* `mission` (mission): The mission instance.  " );
    DOC( "* `success` (bool): Successful if true else failed.  " );
    DOC_PARAMS( "params" );
    luna::set_fx( lib, "on_mission_end", []( const sol::table & ) {} );

    luna::finalize_lib( lib );
}

void cata::detail::reg_time_types( sol::state &lua )
{
    DOC( "Library for dealing with time primitives." );

    {
        DOC( "Represent fixed point in time" );
        sol::usertype<time_point> ut =
            luna::new_usertype<time_point>(
                lua,
                luna::no_bases,
                luna::constructors < time_point() > ()
            );

        // Constructor method
        luna::set_fx( ut, "from_turn", &time_point::from_turn );

        // Methods
        luna::set_fx( ut, "to_turn", []( const time_point & tp ) -> int { return to_turn<int>( tp ); } );

        luna::set_fx( ut, "is_night", &is_night );
        luna::set_fx( ut, "is_day", &is_day );
        luna::set_fx( ut, "is_dusk", &is_dusk );
        luna::set_fx( ut, "is_dawn", &is_dawn );
        luna::set_fx( ut, "sunrise", []( const time_point & tp ) { return sunrise( tp ); } );
        luna::set_fx( ut, "sunset", []( const time_point & tp ) { return sunset( tp ); } );
        luna::set_fx( ut, "moon_phase", &get_moon_phase );
        luna::set_fx( ut, "season", []( const time_point & tp ) { return calendar::name_season( season_of_year( tp ) ); } );


        luna::set_fx( ut, "second_of_minute", []( const time_point & tp ) -> int { return to_turn<int>( tp ) % 60; } );
        luna::set_fx( ut, "minute_of_hour", []( const time_point & tp ) -> int { return minute_of_hour<int>( tp ); } );
        luna::set_fx( ut, "hour_of_day", []( const time_point & tp ) -> int { return hour_of_day<int>( tp ); } );

        // (De-)Serialization
        reg_serde_functions( ut );

        luna::set_fx( ut, "to_string_time_of_day", &to_string_time_of_day );

        // To string
        // We're using Lua meta function here to make it work seamlessly with native Lua tostring()
        luna::set_fx( ut, sol::meta_function::to_string,
                      sol::resolve<std::string( const time_point & )>( to_string ) );

        // Equality operator
        // It's defined as inline friend function inside point class, we can't access it and so have to improvise
        luna::set_fx( ut, sol::meta_function::equal_to, []( const time_point & a, const time_point & b ) { return a == b; } );

        // Less-then operator
        // Same deal as with equality operator
        luna::set_fx( ut, sol::meta_function::less_than, []( const time_point & a, const time_point & b ) { return a < b; } );

        // Arithmetic operators
        luna::set_fx( ut, sol::meta_function::addition,
                      []( const time_point & a, const time_duration & b ) -> time_point { return a + b; } );
        luna::set_fx( ut, sol::meta_function::subtraction,
                      sol::overload(
                          []( const time_point & a, const time_point & b ) -> time_duration { return a - b; },
                          []( const time_point & a, const time_duration & b ) -> time_point { return a - b; }
                      ) );
    }
    {
        DOC( "Represent duration between 2 fixed points in time" );
        sol::usertype<time_duration> ut =
            luna::new_usertype<time_duration>(
                lua,
                luna::no_bases,
                luna::constructors < time_duration() > ()
            );

        // Constructor methods
        luna::set_fx( ut, "from_turns", []( int t ) { return time_duration::from_turns( t ); } );
        luna::set_fx( ut, "from_seconds", []( int t ) { return time_duration::from_seconds( t ); } );
        luna::set_fx( ut, "from_minutes", []( int t ) { return time_duration::from_minutes( t ); } );
        luna::set_fx( ut, "from_hours", []( int t ) { return time_duration::from_hours( t ); } );
        luna::set_fx( ut, "from_days", []( int t ) { return time_duration::from_days( t ); } );
        luna::set_fx( ut, "from_weeks", []( int t ) { return time_duration::from_weeks( t ); } );

        luna::set_fx( ut, "make_random", []( const time_duration & lo, const time_duration & hi ) { return rng( lo, hi ); } );

        luna::set_fx( ut, "to_turns", []( const time_duration & t ) -> int { return to_turns<int>( t ); } );
        luna::set_fx( ut, "to_seconds", []( const time_duration & t ) -> int { return to_seconds<int>( t ); } );
        luna::set_fx( ut, "to_minutes", []( const time_duration & t ) -> int { return to_minutes<int>( t ); } );
        luna::set_fx( ut, "to_hours", []( const time_duration & t ) -> int { return to_hours<int>( t ); } );
        luna::set_fx( ut, "to_days", []( const time_duration & t ) -> int { return to_days<int>( t ); } );
        luna::set_fx( ut, "to_weeks", []( const time_duration & t ) -> int { return to_weeks<int>( t ); } );

        // (De-)Serialization
        reg_serde_functions( ut );

        // To string
        // We're using Lua meta function here to make it work seamlessly with native Lua tostring()
        luna::set_fx( ut, sol::meta_function::to_string,
                      sol::resolve<std::string( const time_duration & )>( to_string ) );

        luna::set_fx( ut, sol::meta_function::addition,
        []( const time_duration & a, const time_duration & b ) { return a + b; } );
        luna::set_fx( ut, sol::meta_function::subtraction,
        []( const time_duration & a, const time_duration & b ) { return a - b; } );
        luna::set_fx( ut, sol::meta_function::multiplication, []( const time_duration & a, int b ) { return a * b; } );
        luna::set_fx( ut, sol::meta_function::division, []( const time_duration & a, int b ) { return a / b; } );
        luna::set_fx( ut, sol::meta_function::unary_minus, []( const time_duration & a ) { return -a; } );
    }
}

void cata::detail::reg_testing_library( sol::state &lua )
{
    DOC( "Library for testing purposes" );
    luna::userlib lib = luna::begin_lib( lua, "tests_lib" );

    // Regression test for https://github.com/ThePhD/sol2/issues/1444
    luna::set_fx( lib, "my_awesome_lambda_1", []() -> int { return 1; } );
    luna::set_fx( lib, "my_awesome_lambda_2", []() -> int { return 2; } );

    luna::finalize_lib( lib );
}

void cata::reg_all_bindings( sol::state &lua )
{
    using namespace detail;

    override_default_print( lua );
    forbid_unsafe_functions( lua );
    reg_debug_api( lua );
    reg_game_api( lua );
    reg_locale_api( lua );
    reg_date_time_api( lua );
    reg_units( lua );
    reg_skill_level_map( lua );
    reg_damage_instance( lua );
    reg_creature_family( lua );
    reg_point_tripoint( lua );
    reg_item( lua );
    reg_map( lua );
    reg_distribution_grid( lua );
    reg_ui_elements( lua );
    reg_colors( lua );
    reg_enums( lua );
    reg_game_ids( lua );
    mod_bionic_data( lua );
    mod_mutation_branch( lua );
    mod_mutation_category_trait( lua );
    reg_bionics( lua );
#if defined(TILES)
    reg_tint_color( lua );
#endif
    reg_magic( lua );
    reg_names( lua );
    reg_mission( lua );
    reg_mission_type( lua );
    reg_recipe( lua );
    reg_coords_library( lua );
    reg_monster_type_ids( lua );
    reg_monster_groups( lua );
    reg_overmap( lua );
    reg_constants( lua );
    reg_hooks_examples( lua );
    reg_technique( lua );
    reg_types( lua );
    reg_time_types( lua );
    reg_effect( lua );
    reg_field_type( lua );
    reg_testing_library( lua );
    reg_requirement( lua );
    reg_inventory( lua );
    reg_mapgendata( lua );
    reg_perk( lua );
}
