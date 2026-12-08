#include "mutation_data.h" // IWYU pragma: associated
#include "generic_readers.h"
#include "mutation.h" // IWYU pragma: associated

#include <array>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

#include "utils/assign.h"
#include "game/bodypart.h"
#include "color.h"
#include "debug.h"
#include "enchantments/enchantment.h"
#include "utils/generic_factory.h"
#include "json.h"
#include "lua_table_wrapper.h"
#include "memory_fast.h"
#include "rng.h"
#include "utils/string_formatter.h"
#include "utils/string_id.h"
#include "schema.h"
#include "trait_group.h"
#include "translations.h"
#include "type_id_implement.h"

using TraitGroupMap =
    std::map<trait_group::Trait_group_tag, shared_ptr_fast<Trait_group>>;
using TraitSet = std::set<trait_id>;
using trait_reader = auto_flags_reader<trait_id>;

TraitSet trait_blacklist;
TraitGroupMap trait_groups;

namespace
{
generic_factory<mutation_branch> trait_factory( "Mutations", "mutation" );
} // namespace

IMPLEMENT_STRING_AND_INT_IDS( mutation_branch, trait_factory );

static std::vector<dream> all_dreams;
std::map<mutation_category_id, std::vector<trait_id> > mutations_category;
std::map<mutation_category_id, mutation_category_trait> mutation_category_traits;

template<>
bool string_id<Trait_group>::is_valid() const
{
    return trait_groups.contains( *this );
}

static void extract_mod(
    const JsonObject &j, std::unordered_map<std::pair<bool, std::string>, int, cata::tuple_hash> &data,
    const std::string &mod_type, bool active, const std::string &type_key )
{
    int val = j.get_int( mod_type, 0 );
    if( val != 0 ) {
        data[std::make_pair( active, type_key )] = val;
    }
}

static void load_mutation_mods(
    const JsonObject &jsobj, const std::string &member,
    std::unordered_map<std::pair<bool, std::string>, int, cata::tuple_hash> &mods )
{
    if( jsobj.has_object( member ) ) {
        JsonObject j = jsobj.get_object( member );
        bool active = false;
        if( member == "active_mods" ) {
            active = true;
        }
        //                   json field             type key
        extract_mod( j, mods, "str_mod",     active, "STR" );
        extract_mod( j, mods, "dex_mod",     active, "DEX" );
        extract_mod( j, mods, "per_mod",     active, "PER" );
        extract_mod( j, mods, "int_mod",     active, "INT" );
    }
}

void mutation_category_trait::load( const JsonObject &jsobj )
{
    mutation_category_trait new_category;
    jsobj.read( "id", new_category.id, true );
    new_category.raw_name = jsobj.get_string( "name" );
    if( jsobj.has_array( "threshold_muts" ) ) {
        for( auto id : jsobj.get_string_array( "threshold_muts" ) ) {
            new_category.threshold_muts.push_back( trait_id( id ) );
        }
    } else {
        new_category.threshold_muts.push_back( trait_id( jsobj.get_string( "threshold_mut" ) ) );
    }


    new_category.raw_mutagen_message = jsobj.get_string( "mutagen_message" );
    new_category.mutagen_hunger  = jsobj.get_int( "mutagen_hunger", 10 );
    new_category.mutagen_thirst  = jsobj.get_int( "mutagen_thirst", 10 );
    new_category.mutagen_pain    = jsobj.get_int( "mutagen_pain", 0 );
    new_category.mutagen_fatigue = jsobj.get_int( "mutagen_fatigue", 5 );
    new_category.mutagen_morale  = jsobj.get_int( "mutagen_morale", 0 );
    new_category.raw_iv_message = jsobj.get_string( "iv_message" );
    new_category.iv_min_mutations    = jsobj.get_int( "iv_min_mutations", 1 );
    new_category.iv_additional_mutations = jsobj.get_int( "iv_additional_mutations", 2 );
    new_category.iv_additional_mutations_chance = jsobj.get_int( "iv_additional_mutations_chance", 3 );
    new_category.iv_hunger   = jsobj.get_int( "iv_hunger", 10 );
    new_category.iv_thirst   = jsobj.get_int( "iv_thirst", 10 );
    new_category.iv_pain     = jsobj.get_int( "iv_pain", 2 );
    new_category.iv_fatigue  = jsobj.get_int( "iv_fatigue", 5 );
    new_category.iv_morale   = jsobj.get_int( "iv_morale", 0 );
    new_category.iv_morale_max   = jsobj.get_int( "iv_morale_max", 0 );
    new_category.iv_sound = jsobj.get_bool( "iv_sound", false );
    new_category.raw_iv_sound_message = jsobj.get_string( "iv_sound_message",
                                        translate_marker( "You inject yoursel-arRGH!" ) );
    new_category.raw_iv_sound_id = jsobj.get_string( "iv_sound_id", "shout" );
    new_category.raw_iv_sound_variant = jsobj.get_string( "iv_sound_variant", "default" );
    new_category.iv_noise = jsobj.get_int( "iv_noise", 0 );
    new_category.iv_sleep = jsobj.get_bool( "iv_sleep", false );
    new_category.raw_iv_sleep_message = jsobj.get_string( "iv_sleep_message",
                                        translate_marker( "You fall asleep." ) );
    new_category.iv_sleep_dur = jsobj.get_int( "iv_sleep_dur", 0 );
    static_cast<void>( translate_marker_context( "memorial_male", "Crossed a threshold" ) );
    static_cast<void>( translate_marker_context( "memorial_female", "Crossed a threshold" ) );
    new_category.raw_memorial_message = jsobj.get_string( "memorial_message",
                                        "Crossed a threshold" );
    new_category.raw_junkie_message = jsobj.get_string( "junkie_message",
                                      translate_marker( "Oh, yeah!  That's the stuff!" ) );

    mutation_category_traits[new_category.id] = new_category;
}

std::string mutation_category_trait::name() const
{
    return _( raw_name );
}

std::string mutation_category_trait::mutagen_message() const
{
    return _( raw_mutagen_message );
}

std::string mutation_category_trait::iv_message() const
{
    return _( raw_iv_message );
}

std::string mutation_category_trait::iv_sound_message() const
{
    return _( raw_iv_sound_message );
}

std::string mutation_category_trait::iv_sound_id() const
{
    return _( raw_iv_sound_id );
}

std::string mutation_category_trait::iv_sound_variant() const
{
    return _( raw_iv_sound_variant );
}

std::string mutation_category_trait::iv_sleep_message() const
{
    return _( raw_iv_sleep_message );
}

std::string mutation_category_trait::junkie_message() const
{
    return _( raw_junkie_message );
}

std::string mutation_category_trait::memorial_message_male() const
{
    return pgettext( "memorial_male", raw_memorial_message.c_str() );
}

std::string mutation_category_trait::memorial_message_female() const
{
    return pgettext( "memorial_female", raw_memorial_message.c_str() );
}

const std::map<mutation_category_id, mutation_category_trait> &mutation_category_trait::get_all()
{
    return mutation_category_traits;
}

const mutation_category_trait &mutation_category_trait::get_category(
    const mutation_category_id &category_id )
{
    return mutation_category_traits.find( category_id )->second;
}

void mutation_category_trait::reset()
{
    mutation_category_traits.clear();
}

void mutation_category_trait::check_consistency()
{
    for( const auto &pr : mutation_category_traits ) {
        const mutation_category_trait &cat = pr.second;
        if( !( cat.threshold_muts.size() == 1 ) ) {
            for( auto mut : cat.threshold_muts ) {
                if( !mut.is_valid() && ( mut != trait_id::NULL_ID() ) ) {
                    debugmsg( "Mutation category %s has threshold mutation %s, which does not exist",
                              cat.id.c_str(), mut.c_str() );
                }
            }

        }
    }
}

static mut_attack load_mutation_attack( const JsonObject &jo )
{
    mut_attack ret;
    jo.read( "attack_text_u", ret.attack_text_u );
    jo.read( "attack_text_npc", ret.attack_text_npc );
    jo.read( "required_mutations", ret.required_mutations );
    jo.read( "blocker_mutations", ret.blocker_mutations );
    jo.read( "hardcoded_effect", ret.hardcoded_effect );

    if( jo.has_string( "body_part" ) ) {
        ret.bp = get_body_part_token( jo.get_string( "body_part" ) );
    }

    jo.read( "chance", ret.chance );

    if( jo.has_array( "base_damage" ) ) {
        ret.base_damage = load_damage_instance( jo.get_array( "base_damage" ) );
    } else if( jo.has_object( "base_damage" ) ) {
        JsonObject jo_dam = jo.get_object( "base_damage" );
        ret.base_damage = load_damage_instance( jo_dam );
    }

    if( jo.has_array( "strength_damage" ) ) {
        ret.strength_damage = load_damage_instance( jo.get_array( "strength_damage" ) );
    } else if( jo.has_object( "strength_damage" ) ) {
        JsonObject jo_dam = jo.get_object( "strength_damage" );
        ret.strength_damage = load_damage_instance( jo_dam );
    }

    if( ret.attack_text_u.empty() || ret.attack_text_npc.empty() ) {
        jo.throw_error( "Attack message unset" );
    }

    if( !ret.hardcoded_effect && ret.base_damage.empty() && ret.strength_damage.empty() ) {
        jo.throw_error( "Damage unset" );
    } else if( ret.hardcoded_effect && ( !ret.base_damage.empty() || !ret.strength_damage.empty() ) ) {
        jo.throw_error( "Damage and hardcoded effect are both set (must be one, not both)" );
    }

    if( ret.chance <= 0 ) {
        jo.throw_error( "Chance of procing must be set and positive" );
    }

    return ret;
}

static social_modifiers load_mutation_social_mods( const JsonObject &jo )
{
    social_modifiers ret;
    jo.read( "lie", ret.lie );
    jo.read( "persuade", ret.persuade );
    jo.read( "intimidate", ret.intimidate );
    return ret;
}

void mutation_branch::register_lua_mutation( mutation_branch mut )
{
    trait_factory.insert( mut );
}

mut_transform::mut_transform() : active( false ), moves( 0 ) {}

bool mut_transform::load( const JsonObject &jsobj, const std::string &member )
{
    JsonObject j = jsobj.get_object( member );

    assign( j, "target", target );
    assign( j, "msg_transform", msg_transform );
    assign( j, "active", active );
    assign( j, "moves", moves );

    return true;
}

// Unified field loading for mutation_branch - works with JSON and Lua
SCHEMA_FIELDS_BEGIN( mutation_branch )
{
    // Mandatory fields
    SCHEMA_FIELD_MANDATORY( "id", id )
    SCHEMA_FIELD_MANDATORY( "name", raw_name )
    SCHEMA_FIELD_MANDATORY( "description", raw_desc )
    SCHEMA_FIELD_MANDATORY( "points", points )

    // Boolean fields
    SCHEMA_FIELD_OPTIONAL( "visibility", visibility, 0 )
    SCHEMA_FIELD_OPTIONAL( "ugliness", ugliness, 0 )
    SCHEMA_FIELD_OPTIONAL( "starting_trait", startingtrait, false )
    SCHEMA_FIELD_OPTIONAL( "random_starting_trait", randomstartingtrait, startingtrait )
    SCHEMA_FIELD_OPTIONAL( "mixed_effect", mixed_effect, false )
    SCHEMA_FIELD_OPTIONAL( "active", activated, false )
    SCHEMA_FIELD_OPTIONAL( "starts_active", starts_active, false )
    SCHEMA_FIELD_OPTIONAL( "allow_soft_gear", allow_soft_gear, false )
    SCHEMA_FIELD_OPTIONAL( "allowed_items_only", allowed_items_only, false )
    SCHEMA_FIELD_OPTIONAL( "cost", cost, 0 )
    SCHEMA_FIELD_OPTIONAL( "time", cooldown, 0 )
    SCHEMA_FIELD_OPTIONAL( "hunger", hunger, false )
    SCHEMA_FIELD_OPTIONAL( "bionic", bionic, false )
    SCHEMA_FIELD_OPTIONAL( "thirst", thirst, false )
    SCHEMA_FIELD_OPTIONAL( "fatigue", fatigue, false )
    SCHEMA_FIELD_OPTIONAL( "stamina", stamina, false )
    SCHEMA_FIELD_OPTIONAL( "mana", mana, false )
    SCHEMA_FIELD_OPTIONAL( "health", health, false )
    SCHEMA_FIELD_OPTIONAL( "pain", pain, false )
    SCHEMA_FIELD_OPTIONAL( "valid", valid, true )
    SCHEMA_FIELD_OPTIONAL( "purifiable", purifiable, true )
    SCHEMA_FIELD_OPTIONAL( "threshold", threshold, false )
    SCHEMA_FIELD_OPTIONAL( "profession", profession, false )
    SCHEMA_FIELD_OPTIONAL( "debug", debug, false )
    SCHEMA_FIELD_OPTIONAL( "player_display", player_display, true )

    // Float fields
    SCHEMA_FIELD_OPTIONAL( "pain_recovery", pain_recovery, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "healing_awake", healing_awake, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "healing_resting", healing_resting, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "mending_modifier", mending_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "hp_modifier", hp_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "hp_modifier_secondary", hp_modifier_secondary, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "hp_adjustment", hp_adjustment, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "stealth_modifier", stealth_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "str_modifier", str_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "dodge_modifier", dodge_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "speed_modifier", speed_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "movecost_modifier", movecost_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "movecost_flatground_modifier", movecost_flatground_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "movecost_obstacle_modifier", movecost_obstacle_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "movecost_swim_modifier", movecost_swim_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "attackcost_modifier", attackcost_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "falling_damage_multiplier", falling_damage_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "max_stamina_modifier", max_stamina_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "weight_capacity_modifier", weight_capacity_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "hearing_modifier", hearing_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "noise_modifier", noise_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "temperature_speed_modifier", temperature_speed_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "metabolism_modifier", metabolism_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "kcal_scale", kcal_scale, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "thirst_modifier", thirst_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "fatigue_modifier", fatigue_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "fatigue_regen_modifier", fatigue_regen_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "stamina_regen_modifier", stamina_regen_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "overmap_sight", overmap_sight, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "overmap_multiplier", overmap_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "night_vision_range", night_vision_range, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "local_detail_sight", local_detail_sight, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "reading_speed_multiplier", reading_speed_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "skill_rust_multiplier", skill_rust_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "packmule_modifier", packmule_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "crafting_speed_modifier", crafting_speed_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "construction_speed_modifier", construction_speed_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "scent_modifier", scent_modifier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "healthy_rate", healthy_rate, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "mana_modifier", mana_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "mana_multiplier", mana_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "mana_regen_multiplier", mana_regen_multiplier, 1.0f )
    SCHEMA_FIELD_OPTIONAL( "mutagen_target_modifier", mutagen_target_modifier, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "pierce_dmg_bonus", pierce_dmg_bonus, 0.0f )
    SCHEMA_FIELD_OPTIONAL( "bleed_resist", bleed_resist, 0.0f )

    // Integer fields
    SCHEMA_FIELD_OPTIONAL( "cut_dmg_bonus", cut_dmg_bonus, 0 )
    SCHEMA_FIELD_OPTIONAL( "bash_dmg_bonus", bash_dmg_bonus, 0 )
    SCHEMA_FIELD_OPTIONAL( "butchering_quality", butchering_quality, 0 )
    SCHEMA_FIELD_OPTIONAL( "weakness_to_water", weakness_to_water, 0 )

    // Optional fields (default-constructed)
    SCHEMA_FIELD_OPTIONAL_NOVAL( "apperance_description", raw_apperance_desc )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "scent_intensity", scent_intensity )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "scent_mask", scent_mask )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "scent_type", scent_typeid )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "body_size", body_size )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "allowed_category", allowed_category )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "can_only_eat", can_only_eat )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "can_only_heal_with", can_only_heal_with )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "can_heal_with", can_heal_with )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "ignored_by", ignored_by )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "initial_ma_styles", initial_ma_styles )
    SCHEMA_FIELD_OPTIONAL_NOVAL( "enchantments", enchantments )

    // Fields with custom readers
    SCHEMA_FIELD_OPTIONAL_READER( "prereqs", prereqs, trait_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "prereqs2", prereqs2, trait_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "cancels", cancels, trait_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "prevents", prevents, auto_flags_reader<trait_id> {} )
    SCHEMA_FIELD_OPTIONAL_READER( "changes_to", replacements, trait_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "leads_to", additions, trait_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "flags", flags, auto_flags_reader<trait_flag_str_id> {} )
    SCHEMA_FIELD_OPTIONAL_READER( "types", types, string_reader{} )
    SCHEMA_FIELD_OPTIONAL_READER( "category", category, string_id_reader<mutation_category_trait> {} )
    SCHEMA_FIELD_OPTIONAL_READER( "no_cbm_on_bp", no_cbm_on_bp, auto_flags_reader<bodypart_str_id> {} )
    SCHEMA_FIELDS_END()
}

// Explicit template instantiations for JSON and Lua loading
template void mutation_branch::load_fields<JsonObject>( const JsonObject &, bool );
template void mutation_branch::load_fields<LuaTableWrapper>( const LuaTableWrapper &, bool );

void mutation_branch::load( const JsonObject &jo, const std::string & )
{
    load_fields( jo, was_loaded );


    // Nested object fields
    if( jo.has_object( "spawn_item" ) ) {
        auto si = jo.get_object( "spawn_item" );
        optional( si, was_loaded, "type", spawn_item );
        optional( si, was_loaded, "message", raw_spawn_item_message );
    }
    if( jo.has_object( "ranged_mutation" ) ) {
        auto si = jo.get_object( "ranged_mutation" );
        optional( si, was_loaded, "type", ranged_mutation );
        optional( si, was_loaded, "message", raw_ranged_mutation_message );
    }
    if( jo.has_object( "transform" ) ) {
        transform = cata::make_value<mut_transform>();
        transform->load( jo, "transform" );
    }

    // Array with special two-element format [min, max]
    if( jo.has_array( "bodytemp_modifiers" ) ) {
        auto bodytemp_array = jo.get_array( "bodytemp_modifiers" );
        bodytemp_min = units::from_legacy_bodypart_temp_delta( bodytemp_array.get_int( 0 ) );
        bodytemp_max = units::from_legacy_bodypart_temp_delta( bodytemp_array.get_int( 1 ) );
        if( bodytemp_max < bodytemp_min ) {
            std::swap( bodytemp_min, bodytemp_max );
            jo.throw_error( _( "First temperature modifier can't be higher than the second" ),
                            "bodytemp_modifiers" );
        }
    }

    auto legacy_bodytemp_sleep = units::to_legacy_bodypart_temp_delta( bodytemp_sleep );
    optional( jo, was_loaded, "bodytemp_sleep", legacy_bodytemp_sleep, 0 );
    bodytemp_sleep = units::from_legacy_bodypart_temp_delta( legacy_bodytemp_sleep );
    // Conditional default based on other fields
    unsigned short tier_default;
    if( jo.has_array( "threshreq" ) ) {
        tier_default = !( jo.get_array( "threshreq" ).empty() ) ? 1 : 0;
    } else if( jo.has_string( "threshreq" ) ) {
        tier_default = !( jo.get_string( "threshreq" ).empty() ) ? 1 : 0;
    } else {
        tier_default = 0;
    }
    optional( jo, was_loaded, "threshold_tier", threshold_tier, tier_default );

    // Array of pairs with special parsing
    for( JsonArray pair : jo.get_array( "vitamin_rates" ) ) {
        vitamin_rates.emplace( vitamin_id( pair.get_string( 0 ) ),
                               time_duration::from_turns( pair.get_int( 1 ) ) );
    }

    // Nested array structure
    for( JsonArray pair : jo.get_array( "vitamins_absorb_multi" ) ) {
        std::map<vitamin_id, double> vit;
        for( JsonArray vitamins : pair.get_array( 1 ) ) {
            vit.emplace( vitamin_id( vitamins.get_string( 0 ) ), vitamins.get_float( 1 ) );
        }
        vitamin_absorb_multi.emplace( material_id( pair.get_string( 0 ) ), vit );
    }

    // Nested objects with min/max
    if( jo.has_object( "rand_cut_bonus" ) ) {
        JsonObject sm = jo.get_object( "rand_cut_bonus" );
        rand_cut_bonus.first = sm.get_int( "min" );
        rand_cut_bonus.second = sm.get_int( "max" );
    }

    if( jo.has_object( "rand_bash_bonus" ) ) {
        JsonObject sm = jo.get_object( "rand_bash_bonus" );
        rand_bash_bonus.first = sm.get_int( "min" );
        rand_bash_bonus.second = sm.get_int( "max" );
    }

    if( jo.has_object( "social_modifiers" ) ) {
        JsonObject sm = jo.get_object( "social_modifiers" );
        social_mods = load_mutation_social_mods( sm );
    }

    // Custom loader function
    load_mutation_mods( jo, "passive_mods", mods );

    optional( jo, was_loaded, "allowed_items", allowed_items, auto_flags_reader<flag_id> {} );
    optional( jo, was_loaded, "restricts_gear", restricts_gear, bodypart_reader{} );
    if( jo.has_array( "mut_enchantments" ) ) {
        for( JsonObject jsobj : jo.get_array( "mut_enchantments" ) ) {
            enchantment ench;
            ench.load( jsobj );
            if( !ench.id.is_empty() ) {
                ench = ench.id.obj();
            }
            bool addable = false;
            // If it can be combined with another one combine it
            for( enchantment &oench : mut_enchantments ) {
                if( oench.add( ench ) ) {
                    addable = true;
                    break;
                }
            }
            if( !addable ) {
                mut_enchantments.push_back( ench );
            }
        }
    }

    // Array of [id, value] pairs
    for( JsonArray ja : jo.get_array( "spells_learned" ) ) {
        const spell_id sp( ja.next_string() );
        spells_learned.emplace( sp, ja.next_int() );
    }

    for( JsonArray ja : jo.get_array( "craft_skill_bonus" ) ) {
        const skill_id skid( ja.next_string() );
        if( skid.is_valid() ) {
            craft_skill_bonus.emplace( skid, ja.next_int() );
        } else {
            jo.throw_error( "invalid skill_id" );
        }
    }

    // Array of [bodypart, value] pairs
    for( JsonArray ja : jo.get_array( "lumination" ) ) {
        const body_part bp = get_body_part_token( ja.next_string() );
        lumination.emplace( bp, static_cast<float>( ja.next_float() ) );
    }

    for( JsonArray ja : jo.get_array( "anger_relations" ) ) {
        const species_id spe = species_id( ja.next_string() );
        anger_relations.emplace( spe, ja.next_int() );
    }

    // Complex nested objects
    for( JsonObject wp : jo.get_array( "wet_protection" ) ) {
        std::string part_id = wp.get_string( "part" );
        int ignored = wp.get_int( "ignored", 0 );
        int neutral = wp.get_int( "neutral", 0 );
        int good = wp.get_int( "good", 0 );
        tripoint protect = tripoint( ignored, neutral, good );
        protection[get_body_part_token( part_id )] = protect;
    }

    for( JsonArray ea : jo.get_array( "encumbrance_always" ) ) {
        std::string part_id = ea.next_string();
        int enc = ea.next_int();
        encumbrance_always[get_body_part_token( part_id )] = enc;
    }

    for( JsonArray ec : jo.get_array( "encumbrance_covered" ) ) {
        std::string part_id = ec.next_string();
        int enc = ec.next_int();
        encumbrance_covered[get_body_part_token( part_id )] = enc;
    }

    // Complex armor loading with special "ALL" handling
    for( JsonObject ao : jo.get_array( "armor" ) ) {
        auto parts = ao.get_tags( "parts" );
        std::set<body_part> bps;
        for( const std::string &part_string : parts ) {
            if( part_string == "ALL" ) {
                bps.insert( all_body_parts.begin(), all_body_parts.end() );
            } else {
                bps.insert( get_body_part_token( part_string ) );
            }
        }

        resistances res = load_resistances_instance( ao );

        for( body_part bp : bps ) {
            armor[ bp ] = res;
        }
    }

    if( jo.has_array( "attacks" ) ) {
        for( JsonObject ao : jo.get_array( "attacks" ) ) {
            attacks_granted.emplace_back( load_mutation_attack( ao ) );
        }
    } else if( jo.has_object( "attacks" ) ) {
        JsonObject attack = jo.get_object( "attacks" );
        attacks_granted.emplace_back( load_mutation_attack( attack ) );
    }
}

std::string mutation_branch::spawn_item_message() const
{
    return _( raw_spawn_item_message );
}

std::string mutation_branch::ranged_mutation_message() const
{
    return _( raw_ranged_mutation_message );
}

std::string mutation_branch::name() const
{
    return raw_name.translated();
}

std::string mutation_branch::desc() const
{
    return raw_desc.translated();
}

std::string mutation_branch::apperance_desc() const
{
    return raw_apperance_desc.translated();
}

static void check_consistency( const std::vector<trait_id> &mvec, const trait_id &mid,
                               const std::string &what )
{
    for( const auto &m : mvec ) {
        if( !m.is_valid() ) {
            debugmsg( "mutation %s refers to undefined %s %s", mid.c_str(), what.c_str(), m.c_str() );
        }
    }
}

void mutation_branch::check() const
{
    const std::optional<scenttype_id> &s_id = scent_typeid;
    const std::map<species_id, int> &an_id = anger_relations;
    for( const auto &style : initial_ma_styles ) {
        if( !style.is_valid() ) {
            debugmsg( "mutation %s refers to undefined martial art style %s", id.c_str(), style.c_str() );
        }
    }
    for( const std::string &type : types ) {
        if( !mutation_type_exists( type ) ) {
            debugmsg( "mutation %s refers to undefined mutation type %s", id.c_str(), type );
        }
    }
    if( transform ) {
        const trait_id tid = transform->target;
        if( !tid.is_valid() ) {
            debugmsg( "mutation %s transform uses undefined target %s", id.c_str(), tid.c_str() );
        }
    }
    for( const std::pair<species_id, int> elem : an_id ) {
        if( !elem.first.is_valid() ) {
            debugmsg( "mutation %s refers to undefined species id %s", id.c_str(), elem.first.c_str() );
        }
    }
    if( s_id && !s_id.value().is_valid() ) {
        debugmsg( "mutation %s refers to undefined scent type %s", id.c_str(), s_id.value().c_str() );
    }
    for( const enchantment_id &ench : enchantments ) {
        ench->check();
    }
    std::set<enchantment_condition_type> incompatible_cond_types = {
        enchantment_condition_type::ITEM,
        enchantment_condition_type::ITEM_CHARACTER
    };
    for( const auto &ench : mut_enchantments ) {
        ench.check( incompatible_cond_types );
    }
    for( const auto &flag : flags ) {
        if( !flag.is_valid() ) {
            debugmsg( "mutation %s refers to undefined mutation flag %s", id, flag );
        }
    }
    ::check_consistency( prereqs, id, "prereq" );
    ::check_consistency( prereqs2, id, "prereqs2" );
    ::check_consistency( cancels, id, "cancels" );
    ::check_consistency( replacements, id, "replacements" );
    ::check_consistency( additions, id, "additions" );
}

void mutation_branch::check_consistency()
{
    mutation_type_check_consistency();

    for( const auto &[id, group_ptr] : trait_groups ) {
        group_ptr->check_consistency( id.str() );
    }
}

nc_color mutation_branch::get_display_color() const
{
    if( threshold || profession ) {
        return c_white;
    } else if( debug ) {
        return c_light_cyan;
    } else if( mixed_effect ) {
        return c_pink;
    } else if( points > 0 ) {
        return c_light_green;
    } else if( points < 0 ) {
        return c_light_red;
    } else {
        return c_yellow;
    }
}

std::string mutation_branch::get_name( const trait_id &mutation_id )
{
    return mutation_id->name();
}

const std::vector<mutation_branch> &mutation_branch::get_all()
{
    return trait_factory.get_all();
}

void mutation_branch::resolve_lua_callbacks(
    const std::map<std::string, std::unique_ptr<lua_mutation_callback_actor>> &actors )
{
    for( const mutation_branch &mb : trait_factory.get_all() ) {
        auto it = actors.find( mb.id.str() );
        if( it != actors.end() ) {
            mb.lua_callbacks = it->second.get();
        }
    }
}

void mutation_branch::reset_all()
{
    mutations_category.clear();
    trait_blacklist.clear();
    trait_groups.clear();
    trait_groups.emplace( trait_group::Trait_group_tag( "EMPTY_GROUP" ),
                          make_shared_fast<Trait_group_collection>( 100 ) );
}

void dreams::load( const JsonObject &jo )
{
    dream newdream;

    jo.read( "strength", newdream.strength );
    jo.read( "category", newdream.category, true );
    jo.read( "messages", newdream.messages );

    all_dreams.push_back( newdream );
}

void dreams::clear()
{
    all_dreams.clear();
}

std::string dreams::get_random_for_category( const mutation_category_id &cat, int strength )
{
    std::vector<const dream *> valid_dreams;
    for( const dream &d : all_dreams ) {
        if( ( d.category == cat ) && ( d.strength == strength ) ) {
            valid_dreams.push_back( &d );
        }
    }
    if( valid_dreams.empty() ) {
        return "";
    }
    const dream *selected_dream = random_entry( valid_dreams );
    return random_entry( selected_dream->messages ).translated();
}

bool trait_display_sort( const trait_id &a, const trait_id &b ) noexcept
{
    if( a->get_display_color() > b->get_display_color() ) {
        return true;
    }
    if( a->get_display_color() < b->get_display_color() ) {
        return false;
    }

    return localized_compare( a->name(), b->name() );
}

bool trait_display_nocolor_sort( const trait_id &a, const trait_id &b ) noexcept
{
    return localized_compare( a->name(), b->name() );
}

void mutation_branch::load_trait_blacklist( const JsonObject &jsobj )
{
    for( const std::string line : jsobj.get_array( "traits" ) ) {
        trait_blacklist.insert( trait_id( line ) );
    }
}

bool mutation_branch::trait_is_blacklisted( const trait_id &tid )
{
    return trait_blacklist.contains( tid );
}

void mutation_branch::finalize()
{
    for( const auto &ench : mut_enchantments ) {
        const_cast<enchantment &>( ench ).finalize();
    }
}

void mutation_branch::finalize_all()
{
    for( const mutation_branch &branch : get_all() ) {
        for( const mutation_category_id &cat : branch.category ) {
            mutations_category[cat].emplace_back( branch.id );
        }
    }
    for( auto &trait : trait_blacklist ) {
        if( !trait.is_valid() ) {
            debugmsg( "trait on blacklist %s does not exist", trait.c_str() );
        }
    }
}

void mutation_branch::load_trait_group( const JsonObject &jsobj )
{
    const trait_group::Trait_group_tag group_id( jsobj.get_string( "id" ) );
    const std::string subtype = jsobj.get_string( "subtype", "old" );
    load_trait_group( jsobj, group_id, subtype );
}

static Trait_group &make_group_or_throw( const trait_group::Trait_group_tag &gid,
        bool is_collection )
{
    // NOTE: If the gid is already in the map, emplace will just return an iterator to it
    auto found = ( is_collection
                   ? trait_groups.emplace( gid, make_shared_fast<Trait_group_collection>( 100 ) )
                   : trait_groups.emplace( gid, make_shared_fast<Trait_group_distribution>( 100 ) ) ).first;
    // Evidently, making the collection/distribution separation better has made the code for this check worse.
    if( is_collection ) {
        if( dynamic_cast<Trait_group_distribution *>( found->second.get() ) ) {
            throw std::runtime_error( string_format(
                                          R"("mutation group "%s" already defined with type "distribution")", gid.str() ) );
        }
    } else {
        if( dynamic_cast<Trait_group_collection *>( found->second.get() ) ) {
            throw std::runtime_error( string_format(
                                          R"("mutation group "%s" already defined with type "collection")", gid.str() ) );
        }
    }
    return *found->second;
}

void mutation_branch::load_trait_group( const JsonArray &entries,
                                        const trait_group::Trait_group_tag &gid, const bool is_collection )
{
    Trait_group &tg = make_group_or_throw( gid, is_collection );

    for( const JsonValue entry : entries ) {
        // Backwards-compatibility with old format ["TRAIT", 100]
        if( entry.test_array() ) {
            JsonArray subarr = entry.get_array();

            trait_id id( subarr.get_string( 0 ) );
            tg.add_entry( std::make_unique<Single_trait_creator>( id, subarr.get_int( 1 ) ) );
            // Otherwise load new format {"trait": ... } or {"group": ...}
        } else {
            JsonObject subobj = entry.get_object();
            add_entry( tg, subobj );
        }
    }
}

void mutation_branch::load_trait_group( const JsonObject &jsobj,
                                        const trait_group::Trait_group_tag &gid,
                                        const std::string &subtype )
{
    if( subtype != "distribution" && subtype != "collection" && subtype != "old" ) {
        jsobj.throw_error( "unknown trait group type", "subtype" );
    }

    Trait_group &tg = make_group_or_throw( gid, subtype == "collection" || subtype == "old" );

    // TODO: (sm) Looks like this makes the new code backwards-compatible with the old format. Great if so!
    if( subtype == "old" ) {
        for( JsonArray pair : jsobj.get_array( "traits" ) ) {
            tg.add_trait_entry( trait_id( pair.get_string( 0 ) ), pair.get_int( 1 ) );
        }
        return;
    }

    // TODO: (sm) Taken from item_factory.cpp almost verbatim. Ensure that these work!
    if( jsobj.has_member( "entries" ) ) {
        for( JsonObject subobj : jsobj.get_array( "entries" ) ) {
            add_entry( tg, subobj );
        }
    }
    if( jsobj.has_member( "traits" ) ) {
        for( const JsonValue entry : jsobj.get_array( "traits" ) ) {
            if( entry.test_string() ) {
                tg.add_trait_entry( trait_id( entry.get_string() ), 100 );
            } else if( entry.test_array() ) {
                JsonArray subtrait = entry.get_array();
                tg.add_trait_entry( trait_id( subtrait.get_string( 0 ) ), subtrait.get_int( 1 ) );
            } else {
                JsonObject subobj = entry.get_object();
                add_entry( tg, subobj );
            }
        }
    }
    if( jsobj.has_member( "groups" ) ) {
        for( const JsonValue entry : jsobj.get_array( "groups" ) ) {
            if( entry.test_string() ) {
                tg.add_group_entry( trait_group::Trait_group_tag( entry.get_string() ), 100 );
            } else if( entry.test_array() ) {
                JsonArray subtrait = entry.get_array();
                tg.add_group_entry( trait_group::Trait_group_tag( subtrait.get_string( 0 ) ),
                                    subtrait.get_int( 1 ) );
            } else {
                JsonObject subobj = entry.get_object();
                add_entry( tg, subobj );
            }
        }
    }
}

void mutation_branch::add_entry( Trait_group &tg, const JsonObject &obj )
{
    std::unique_ptr<Trait_creation_data> ptr;
    int probability = obj.get_int( "prob", 100 );
    JsonArray jarr;

    if( obj.has_member( "collection" ) ) {
        ptr = std::make_unique<Trait_group_collection>( probability );
        jarr = obj.get_array( "collection" );
    } else if( obj.has_member( "distribution" ) ) {
        ptr = std::make_unique<Trait_group_distribution>( probability );
        jarr = obj.get_array( "distribution" );
    }

    if( ptr ) {
        Trait_group &tg2 = dynamic_cast<Trait_group &>( *ptr );
        for( const JsonObject job2 : jarr ) {
            add_entry( tg2, job2 );
        }
        tg.add_entry( std::move( ptr ) );
        return;
    }

    if( obj.has_member( "trait" ) ) {
        trait_id id( obj.get_string( "trait" ) );
        ptr = std::make_unique<Single_trait_creator>( id, probability );
    } else if( obj.has_member( "group" ) ) {
        ptr = std::make_unique<Trait_group_creator>( trait_group::Trait_group_tag(
                    obj.get_string( "group" ) ),
                probability );
    }

    if( !ptr ) {
        return;
    }

    tg.add_entry( std::move( ptr ) );
}

shared_ptr_fast<Trait_group> mutation_branch::get_group( const
        trait_group::Trait_group_tag &gid )
{
    auto found = trait_groups.find( gid );
    return found != trait_groups.end() ? found->second : nullptr;
}

std::vector<trait_group::Trait_group_tag> mutation_branch::get_all_group_names()
{
    std::vector<trait_group::Trait_group_tag> rval;
    for( auto &group : trait_groups ) {
        rval.push_back( group.first );
    }
    return rval;
}

template<>
const mutation_category_trait &string_id<mutation_category_trait>::obj() const
{
    return mutation_category_traits.find( *this )->second;
}

bool mutation_category_is_valid( const mutation_category_id &cat )
{
    return mutation_category_traits.contains( cat );
}

template<>
bool string_id<mutation_category_trait>::is_valid() const
{
    return mutation_category_traits.contains( *this );
}
