#include "scenario.h"

#include "debug.h"
#include "utils/generic_factory.h"
#include "generic_readers.h"
#include "json.h"
#include "mapgen/map_extras.h"
#include "game/mission.h"
#include "mutation.h"
#include "profession.h"
#include "rng.h"
#include "start_location.h"
#include "utils/string_id.h"
#include "translations.h"
#include "type_id_implement.h"

#include <algorithm>
#include <cstdlib>

namespace
{
generic_factory<scenario> all_scenarios( "scenario" );
const string_id<scenario> generic_scenario_id( "evacuee" );
} // namespace

IMPLEMENT_STRING_AND_INT_IDS( scenario, all_scenarios );

scen_blacklist sc_blacklist;

scenario::scenario()
    : id( "" ), _name_male( no_translation( "null" ) ),
      _name_female( no_translation( "null" ) ),
      _description_male( no_translation( "null" ) ),
      _description_female( no_translation( "null" ) )
{
}

void scenario::load_scenario( const JsonObject &jo, const std::string &src )
{
    all_scenarios.load( jo, src );
}

void scenario::load( const JsonObject &jo, const std::string & )
{
    // TODO: pretty much the same as in profession::load, but different contexts for pgettext.
    // TODO: maybe combine somehow?
    if( !was_loaded || jo.has_string( "name" ) ) {
        // These may differ depending on the language settings!
        const std::string name = jo.get_string( "name" );
        _name_female = to_translation( "scenario_female", name );
        _name_male = to_translation( "scenario_male", name );
    }

    if( !was_loaded || jo.has_string( "description" ) ) {
        // These also may differ depending on the language settings!
        const std::string desc = jo.get_string( "description" );
        _description_male = to_translation( "scen_desc_male", desc );
        _description_female = to_translation( "scen_desc_female", desc );
    }

    if( !was_loaded || jo.has_string( "start_name" ) ) {
        // Specifying translation context here and above to avoid adding unnecessary json code for every scenario
        // NOLINTNEXTLINE(cata-json-translation-input)
        _start_name = to_translation( "start_name", jo.get_string( "start_name" ) );
    }

    mandatory( jo, was_loaded, "points", _point_cost );

    optional( jo, was_loaded, "blacklist_professions", blacklist );
    optional( jo, was_loaded, "add_professions", extra_professions );
    optional( jo, was_loaded, "professions", professions,
              auto_flags_reader<string_id<profession>> {} );

    optional( jo, was_loaded, "traits", _allowed_traits, auto_flags_reader<trait_id> {} );
    optional( jo, was_loaded, "forced_traits", _forced_traits, auto_flags_reader<trait_id> {} );
    optional( jo, was_loaded, "forbidden_traits", _forbidden_traits, auto_flags_reader<trait_id> {} );
    optional( jo, was_loaded, "bionics", _allowed_bionics, auto_flags_reader<bionic_id> {} );
    optional( jo, was_loaded, "forced_bionics", _forced_bionics, auto_flags_reader<bionic_id> {} );
    optional( jo, was_loaded, "forbidden_bionics", _forbidden_bionics, auto_flags_reader<bionic_id> {} );
    optional( jo, was_loaded, "forbids_bionics", _forbids_bionics );
    optional( jo, was_loaded, "spells", _allowed_spells, auto_flags_reader<spell_id> {} );
    optional( jo, was_loaded, "forbidden_spells", _forbidden_spells, auto_flags_reader<spell_id> {} );
    optional( jo, was_loaded, "forbids_spells", _forbids_spells );
    optional( jo, was_loaded, "forced_perks", _forced_perks, auto_flags_reader<perk_id> {} );
    optional( jo, was_loaded, "allowed_locs", _allowed_locs, auto_flags_reader<start_location_id> {} );
    if( _allowed_locs.empty() ) {
        jo.throw_error( "at least one starting location (member \"allowed_locs\") must be defined" );
    }
    optional( jo, was_loaded, "flags", flags, auto_flags_reader<> {} );
    optional( jo, was_loaded, "map_extra", _map_extra, string_id<map_extra>::NULL_ID() );
    optional( jo, was_loaded, "missions", _missions, auto_flags_reader<mission_type_id> {} );

    if( jo.has_string( "vehicle" ) ) {
        _starting_vehicle = vproto_id( jo.get_string( "vehicle" ) );
    }

    for( JsonArray ja : jo.get_array( "surround_groups" ) ) {
        _surround_groups.emplace_back( mongroup_id( ja.get_string( 0 ) ), ja.get_float( 1 ) );
    }
}

const scenario *scenario::generic()
{
    return &generic_scenario_id.obj();
}

// Strategy: a third of the time, return the generic scenario.  Otherwise, return a scenario,
// weighting 0 cost scenario more likely--the weight of a scenario with cost n is 2/(|n|+2),
// e.g., cost 1 is 2/3rds as likely, cost -2 is 1/2 as likely.
const scenario *scenario::weighted_random()
{
    if( one_in( 3 ) ) {
        return generic();
    }

    const auto &list = all_scenarios.get_all();
    while( true ) {
        const scenario &scen = random_entry_ref( list );

        if( x_in_y( 2, std::abs( scen.point_cost() ) + 2 ) ) {
            return &scen;
        }
        // else reroll in the while loop.
    }
}

const std::vector<scenario> &scenario::get_all()
{
    return all_scenarios.get_all();
}

void scenario::reset()
{
    all_scenarios.reset();
}

void scenario::check_definitions()
{
    for( const auto &scen : all_scenarios.get_all() ) {
        scen.check_definition();
    }
    sc_blacklist.finalize();
}

static void check_traits( const std::set<trait_id> &traits, const string_id<scenario> &ident )
{
    for( auto &t : traits ) {
        if( !t.is_valid() ) {
            debugmsg( "trait %s for scenario %s does not exist", t.c_str(), ident.c_str() );
        }
    }
}

static void check_bionics( const std::set<bionic_id> &bionics, const string_id<scenario> &ident )
{
    for( auto &t : bionics ) {
        if( !t.is_valid() ) {
            debugmsg( "bionic %s for scenario %s does not exist", t.c_str(), ident.c_str() );
        }
    }
}

static void check_spells( const std::set<spell_id> &spells, const string_id<scenario> &ident )
{
    for( auto &t : spells ) {
        if( !t.is_valid() ) {
            debugmsg( "spell %s for scenario %s does not exist", t.c_str(), ident.c_str() );
        }
    }
}

void scenario::check_definition() const
{
    for( auto &p : professions ) {
        if( !p.is_valid() ) {
            debugmsg( "profession %s for scenario %s does not exist", p.c_str(), id.c_str() );
        }
    }
    if( std::ranges::any_of( professions, [&]( const string_id<profession> &p ) {
    return std::count( professions.begin(), professions.end(), p ) > 1;
    } ) ) {
        debugmsg( "Duplicate entries in the professions array." );
    }

    for( auto &l : _allowed_locs ) {
        if( !l.is_valid() ) {
            debugmsg( "starting location %s for scenario %s does not exist", l.c_str(), id.c_str() );
        }
    }

    if( blacklist ) {
        if( professions.empty() ) {
            debugmsg( "Scenario %s: Use an empty whitelist to whitelist everything.", id.c_str() );
        } else {
            permitted_professions(); // Debug msg if every profession is blacklisted
        }
    }

    check_traits( _allowed_traits, id );
    check_traits( _forced_traits, id );
    check_traits( _forbidden_traits, id );
    check_bionics( _allowed_bionics, id );
    check_bionics( _forced_bionics, id );
    check_bionics( _forbidden_bionics, id );
    check_spells( _allowed_spells, id );
    check_spells( _forbidden_spells, id );
    if( has_map_extra() && !_map_extra.is_valid() ) {
        debugmsg( "map extra %s for scenario %s does not exist", _map_extra.c_str(), id.c_str() );
    }

    for( auto &m : _missions ) {
        if( !m.is_valid() ) {
            debugmsg( "starting mission %s for scenario %s does not exist", m.c_str(), id.c_str() );
        }

        if( std::find( m->origins.begin(), m->origins.end(), ORIGIN_GAME_START ) == m->origins.end() ) {
            debugmsg( "starting mission %s for scenario %s must include an origin of ORIGIN_GAME_START",
                      m.c_str(), id.c_str() );
        }
    }

    if( _starting_vehicle && !_starting_vehicle.is_valid() ) {
        debugmsg( "vehicle prototype %s for profession %s does not exist", _starting_vehicle.c_str(),
                  id.c_str() );
    }
}

const string_id<scenario> &scenario::ident() const
{
    return id;
}

std::string scenario::gender_appropriate_name( bool male ) const
{
    if( male ) {
        return _name_male.translated();
    } else {
        return _name_female.translated();
    }
}

std::string scenario::description( bool male ) const
{
    if( male ) {
        return _description_male.translated();
    } else {
        return _description_female.translated();
    }
}

signed int scenario::point_cost() const
{
    return _point_cost;
}

start_location_id scenario::start_location() const
{
    return _allowed_locs.front();
}
start_location_id scenario::random_start_location() const
{
    return random_entry( _allowed_locs );
}

bool scenario::scen_is_blacklisted() const
{
    return !sc_blacklist.allowed_scenarios.contains( id );
}

void scen_blacklist::load_scen_blacklist( const JsonObject &jo, const std::string &src )
{
    sc_blacklist.load( jo, src );
}

void scen_blacklist::load( const JsonObject &jo, const std::string & )
{
    const std::string bl_stype = jo.get_string( "subtype" );

    for( const std::string &line : jo.get_array( "scenarios" ) ) {
        if( bl_stype == "whitelist" ) {
            whitelist_scenarios.emplace( line );
        } else if( bl_stype == "blacklist" ) {
            blacklist_scenarios.emplace( line );
        } else {
            jo.throw_error( "Blacklist subtype is not a valid subtype." );
        }
    }

}

void scen_blacklist::finalize()
{
    std::set<string_id<scenario>> all_scen;
    for( const scenario &scen : scenario::get_all() ) {
        all_scen.insert( scen.ident() );
    }
    for( const string_id<scenario> &sc : blacklist_scenarios ) {
        if( !all_scen.contains( sc ) ) {
            debugmsg( "Scenario blacklist contains invalid scenario" );
        }
    }
    for( const string_id<scenario> &sc : whitelist_scenarios ) {
        if( !all_scen.contains( sc ) ) {
            debugmsg( "Scenario whitelist contains invalid scenario" );
        }
    }

    if( !whitelist_scenarios.empty() ) {
        allowed_scenarios = whitelist_scenarios;
    } else {
        allowed_scenarios = std::move( all_scen );
    }

    for( auto i = allowed_scenarios.begin(); i != allowed_scenarios.end(); ) {
        if( blacklist_scenarios.contains( *i ) ) {
            i = allowed_scenarios.erase( i );
        } else {
            i++;
        }
    }
}

void reset_scenarios_blacklist()
{
    sc_blacklist = scen_blacklist();
}

std::vector<profession_id> scenario::permitted_professions() const
{
    if( !cached_permitted_professions.empty() ) {
        return cached_permitted_professions;
    }

    const auto all = profession::get_all();
    std::vector<profession_id> &res = cached_permitted_professions;
    for( const profession &p : all ) {
        const bool present = std::ranges::find( professions,
                                                p.ident() ) != professions.end();

        bool conflicting_traits = scenario_traits_conflict_with_profession_traits( p );

        if( blacklist || professions.empty() ) {
            if( !present && !p.has_flag( "SCEN_ONLY" ) && !conflicting_traits ) {
                res.push_back( p.ident() );
            }
        } else if( present ) {
            if( !conflicting_traits ) {
                res.push_back( p.ident() );
            } else {
                debugmsg( "Scenario %s and profession %s have conflicting trait requirements",
                          id.c_str(), p.ident().c_str() );
            }
        } else if( extra_professions ) {
            if( !p.has_flag( "SCEN_ONLY" ) && !conflicting_traits ) {
                res.push_back( p.ident() );
            }
        }
    }

    if( res.empty() ) {
        debugmsg( "Scenario %s blacklists all professions.", id );
        res.push_back( profession::generic() );
    }
    return res;
}

bool scenario::scenario_traits_conflict_with_profession_traits( const profession &p ) const
{
    for( auto &pt : p.get_forbidden_traits() ) {
        if( is_locked_trait( pt ) ) {
            return true;
        }
    }

    for( auto &pt : p.get_locked_traits() ) {
        if( is_forbidden_trait( pt ) ) {
            return true;
        }
    }

    //  check if:
    //  locked traits for scenario prevent taking locked traits for professions
    //  locked traits for professions prevent taking locked traits for scenario
    for( auto &st : get_locked_traits() ) {
        for( auto &pt : p.get_locked_traits() ) {
            if( are_conflicting_traits( st, pt ) || are_conflicting_traits( pt, st ) ) {
                return true;
            }
        }
    }
    return false;
}

const profession_id &scenario::weighted_random_profession() const
{
    // Strategy: 1/3 of the time, return the generic profession (if it's permitted).
    // Otherwise, the weight of each permitted profession is 2 / ( |point cost| + 2 )
    const auto choices = permitted_professions();
    if( one_in( 3 ) && choices.front() == profession::generic()->ident() ) {
        return profession::generic();
    }

    while( true ) {
        const profession_id &candidate = random_entry_ref( choices );
        if( x_in_y( 2, 2 + std::abs( candidate->point_cost() ) ) ) {
            return candidate->ident();
        }
    }
    return profession::generic(); // Suppress warnings
}

std::string scenario::prof_count_str() const
{
    if( professions.empty() ) {
        return _( "All" );
    }
    return blacklist ? _( "Almost all" ) : _( "Limited" );
}

std::string scenario::start_name() const
{
    return _start_name.translated();
}


int scenario::start_location_count() const
{
    return _allowed_locs.size();
}

int scenario::start_location_targets_count() const
{
    int cnt = 0;
    for( const auto &sloc : _allowed_locs ) {
        cnt += sloc.obj().targets_count();
    }
    return cnt;
}

vproto_id scenario::vehicle() const
{
    return _starting_vehicle;
}

bool scenario::traitquery( const trait_id &trait ) const
{
    return _allowed_traits.contains( trait ) || is_locked_trait( trait ) ||
           ( !is_forbidden_trait( trait ) && trait->startingtrait );
}

bool scenario::bionicquery( const bionic_id &bionic ) const
{
    return _allowed_bionics.contains( bionic ) || is_locked_bionic( bionic ) ||
           ( !is_forbidden_bionic( bionic ) && bionic->starting_bionic );
}

bool scenario::spellquery( const spell_id &spell ) const
{
    return _allowed_spells.contains( spell ) ||
           ( !is_forbidden_spell( spell ) && spell->starting_spell );
}

std::set<perk_id> scenario::get_perks() const
{
    return _forced_perks;
}

std::set<trait_id> scenario::get_locked_traits() const
{
    return _forced_traits;
}

bool scenario::is_locked_trait( const trait_id &trait ) const
{
    return _forced_traits.contains( trait );
}

bool scenario::is_locked_bionic( const bionic_id &bionic ) const
{
    return _forced_bionics.contains( bionic );
}

auto scenario::get_locked_bionics() const -> std::set<bionic_id>
{
    return _forced_bionics;
}

bool scenario::is_forbidden_trait( const trait_id &trait ) const
{
    return _forbidden_traits.contains( trait );
}

bool scenario::is_forbidden_bionic( const bionic_id &bionic ) const
{
    return _forbidden_bionics.contains( bionic );
}

bool scenario::is_forbidden_spell( const spell_id &spell ) const
{
    return _forbidden_spells.contains( spell );
}

bool scenario::forbids_bionics() const
{
    return _forbids_bionics;
}

bool scenario::forbids_spells() const
{
    return _forbids_spells;
}

auto scenario::allowed_traits() const -> const std::set<trait_id> &
{
    return _allowed_traits;
}

auto scenario::forbidden_traits() const -> const std::set<trait_id> &
{
    return _forbidden_traits;
}

auto scenario::allowed_bionics() const -> const std::set<bionic_id> &
{
    return _allowed_bionics;
}

auto scenario::forbidden_bionics() const -> const std::set<bionic_id> &
{
    return _forbidden_bionics;
}

auto scenario::allowed_spells() const -> const std::set<spell_id> &
{
    return _allowed_spells;
}

auto scenario::forbidden_spells() const -> const std::set<spell_id> &
{
    return _forbidden_spells;
}

auto scenario::forced_spells() const -> const std::set<spell_id> &
{
    return _forced_spells;
}

auto scenario::get_flags() const -> const std::set<std::string> &
{
    return flags;
}

auto scenario::allowed_start_locations() const -> const std::vector<start_location_id> &
{
    return _allowed_locs;
}

bool scenario::has_flag( const std::string &flag ) const
{
    return flags.contains( flag );
}

bool scenario::allowed_start( const start_location_id &loc ) const
{
    auto &vec = _allowed_locs;
    return std::ranges::contains( vec, loc );
}

bool scenario::can_pick( const scenario &current_scenario, const int points ) const
{
    return point_cost() - current_scenario.point_cost() <= points;
}
bool scenario::has_map_extra() const
{
    return _map_extra != string_id<map_extra>::NULL_ID();
}
const string_id<map_extra> &scenario::get_map_extra() const
{
    return _map_extra;
}
const std::vector<mission_type_id> &scenario::missions() const
{
    return _missions;
}
const std::vector<std::pair<mongroup_id, float>> &scenario::surround_groups() const
{
    return _surround_groups;
}
// vim:ts=4:sw=4:et:tw=0:fdm=marker:
