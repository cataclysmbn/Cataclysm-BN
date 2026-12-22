#include "relicgen.h"

#include "calendar.h"
#include "debug.h"
#include "enchantments/enchantment_reader.h"
#include "generic_readers.h"
#include "translations.h"
#include "utils/detached_ptr.h"
#include "enchantments/enchantment.h"
#include "enums.h"
#include "flag.h"
#include "itype.h"
#include "utils/generic_factory.h"
#include "json.h"
#include "monster.h"
#include "mtype.h"
#include "relic.h"
#include "type_id.h"
#include "type_id_implement.h"

#include <algorithm>
#include <optional>
#include <ranges>
#include <sstream>
#include <vector>

namespace
{
generic_factory<relicgen> all_relicgens( "Relic Generation", "relicgen" );
} // namespace

IMPLEMENT_STRING_AND_INT_IDS( relicgen, all_relicgens );

detached_ptr<item> relicgen::generate_relic() const
{
    detached_ptr<item> result;
    if( itypes.empty() ) {
        debugmsg( "Relicgen %s has no valid itypes, it should be called from itemgroups only. Using default artifact item.",
                  id.str() );
        result = item::spawn( itype_id( "relic_baseline_tungsten_cube" ), calendar::turn_zero, -1 );
    } else {
        result = item::spawn( *itypes.pick(), calendar::turn_zero, -1 );
    }
    name_relic( *result );
    set_relicdata( *result );
    return result;
}

void relicgen::name_relic( item &it ) const
{
    std::string name = it.type_name();
    if( !name_prefix.empty() ) {
        name = string_format( "%s %s", name_prefix.pick()->translated(), name );
        it.set_var( "name", name );
    }
    if( !name_postfix.empty() ) {
        name = string_format( "%s %s", name, name_postfix.pick()->translated() );
        it.set_var( "name", name );
    }
}
void relicgen::set_relicdata( item &it ) const
{
    int power = rng( min_power, max_power );
    int used_power = 0;
    relic result;
    std::vector<int> remaining_iterations;
    for( const relicgen_set &set : effects ) {
        remaining_iterations.push_back( rng( set.min_count, set.max_count ) );
    }
    bool effect_added = true;
    while( effect_added ) {
        effect_added = false;
        for( int i = 0; i < effects.size(); i++ ) {
            if( remaining_iterations[i] >= 0 ) {
                relicgen_part part = *effects[i].effects.pick();
                used_power += part.cost;
                if( power < used_power ) {
                    // Give everything a chance
                    used_power -= part.cost;
                    continue;
                }
                for( relic_recharge &recharge : part.recharges ) {
                    result.add_recharge_scheme( recharge );
                }
                for( fake_spell &spell : part.actives ) {
                    result.add_active_effect( spell );
                }
                for( enchantment &ench : part.enchantments ) {
                    result.add_passive_effect( ench );
                }
                effect_added = true;
            }
            remaining_iterations[i] -= 1;
        }
    }
    it.relic_data = cata::make_value<relic>( result );
    it.set_flag( flag_SECRET_ENCHANTMENTS );
}

void relicgen_set::load( const JsonObject &jo )
{
    mandatory( jo, false, "min_count", min_count );
    mandatory( jo, false, "max_count", max_count );
    for( JsonObject jobj : jo.get_array( "effects" ) ) {
        int weight = jobj.get_int( "weight" );
        relicgen_part part;
        part.load( jobj );
        effects.add( part, weight );
    }
}

void relicgen_part::finalize()
{
    for( enchantment &ench : enchantments ) {
        ench.finalize();
    }
}

void relicgen_part::check() const
{
    for( const enchantment &ench : enchantments ) {
        ench.check();
    }
}

void relicgen_part::load( const JsonObject &jo )
{
    mandatory( jo, false, "cost", cost );
    if( jo.has_array( "recharge_scheme" ) ) {
        for( JsonObject jobj : jo.get_array( "recharge_scheme" ) ) {
            relic_recharge recharge;
            recharge.load( jobj );
            recharges.push_back( recharge );
        }
    }
    optional( jo, false, "active_effects", actives );
    optional( jo, false, "enchantments", enchantments, enchantment_reader() );
}

void relicgen::load( const JsonObject &jo, const std::string &src )
{
    optional( jo, was_loaded, "min_power", min_power, 1 );
    optional( jo, was_loaded, "max_power", max_power, 1 );
    for( JsonObject jobj : jo.get_array( "effects" ) ) {
        relicgen_set set;
        set.load( jobj );
        effects.push_back( set );
    }
    optional( jo, was_loaded, "itypes", itypes,
              weighted_int_list_reader<itype_id, auto_flags_reader<itype_id>>( auto_flags_reader<itype_id>(),
                      "itype" ) );
    optional( jo, was_loaded, "name_prefix", name_prefix,
              weighted_int_list_reader<translation, translation_reader>( translation_reader(), "prefix" ) );
    optional( jo, was_loaded, "name_postfix", name_postfix,
              weighted_int_list_reader<translation, translation_reader>( translation_reader(), "postfix" ) );
}

void relicgen_set::finalize()
{
    for( const auto &[val, weight] : effects ) {
        val.check();
    }
}

void relicgen::finalize()
{
    for( const auto &val : effects ) {
        val.check();
    }
}

void relicgen_set::check() const
{
    for( const auto &[val, weight] : effects ) {
        val.check();
    }
}

void relicgen::check() const
{
    for( const auto &val : effects ) {
        val.check();
    }
    for( const auto &[type, weight] : itypes ) {
        if( !type.is_valid() ) {
            debugmsg( "Invalid itype %s in relicgen %s", type, id );
        }
    }
}

std::vector<relicgen> relicgen::get_all()
{
    return all_relicgens.get_all();
}

const relicgen_id relicgen::relicgen_from_natural( artifact_natural_property prop )
{
    switch( prop ) {
        case ARTPROP_WRIGGLING:
            return relicgen_id( "wriggling" );
        case ARTPROP_GLOWING:
            return relicgen_id( "glowing" );
        case ARTPROP_HUMMING:
            return relicgen_id( "humming" );
        case ARTPROP_MOVING:
            return relicgen_id( "moving" );
        case ARTPROP_WHISPERING:
            return relicgen_id( "whispering" );
        case ARTPROP_BREATHING:
            return relicgen_id( "breathing" );
        case ARTPROP_DEAD:
            return relicgen_id( "dead" );
        case ARTPROP_ITCHY:
            return relicgen_id( "itchy" );
        case ARTPROP_GLITTERING:
            return relicgen_id( "glittering" );
        case ARTPROP_ELECTRIC:
            return relicgen_id( "electric" );
        case ARTPROP_SLIMY:
            return relicgen_id( "slimy" );
        case ARTPROP_ENGRAVED:
            return relicgen_id( "engraved" );
        case ARTPROP_CRACKLING:
            return relicgen_id( "crackling" );
        case ARTPROP_WARM:
            return relicgen_id( "warm" );
        case ARTPROP_RATTLING:
            return relicgen_id( "rattling" );
        case ARTPROP_SCALED:
            return relicgen_id( "scaled" );
        case ARTPROP_FRACTAL:
            return relicgen_id( "fractal" );
        case ARTPROP_NULL:
        case ARTPROP_MAX:
            return relicgen_id( "default" );
    }
}
