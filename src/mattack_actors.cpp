#include "mattack_actors.h"

#include "item/ammo_effect.h"
#include "utils/assign.h"
#include "avatar.h"
#include "calendar.h"
#include "creature.h"
#include "game/creature_functions.h"
#include "enums.h"
#include "game.h"
#include "utils/generic_factory.h"
#include "gun_mode.h"
#include "int_id.h"
#include "item.h"
#include "itype.h"
#include "iuse_actor.h"
#include "json.h"
#include "math/line.h"
#include "map/field_type.h"
#include "map/map.h"
#include "map/utils/map_functions.h"
#include "map_iterator.h"
#include "item/material.h"
#include "messages.h"
#include "monster.h"
#include "mtype.h"
#include "npc.h"
#include "player.h"
#include "math/point.h"
#include "ranged.h"
#include "rng.h"
#include "sounds.h"
#include "translations.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_range.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <optional>

static const efftype_id effect_badpoison( "badpoison" );
static const efftype_id effect_bite( "bite" );
static const efftype_id effect_grabbed( "grabbed" );
static const efftype_id effect_grabbing( "grabbing" );
static const efftype_id effect_infected( "infected" );
static const efftype_id effect_laserlocked( "laserlocked" );
static const efftype_id effect_monster_disarmed( "monster_disarmed" );
static const efftype_id effect_poison( "poison" );
static const efftype_id effect_targeted( "targeted" );
static const efftype_id effect_was_laserlocked( "was_laserlocked" );

static const trait_id trait_TOXICFLESH( "TOXICFLESH" );
static const trait_id trait_NORANGEDCRIT( "NO_RANGED_CRIT" );

// Simplified version of the function in monattack.cpp
static bool is_adjacent( const monster &z, const Creature &target )
{
    if( rl_dist( z.bub_pos(), target.bub_pos() ) != 1 ) {
        return false;
    }

    if( !z.can_squeeze_to( target.bub_pos() ) ) {
        return false;
    }

    return z.bub_pos().z() == target.bub_pos().z();
}

void leap_actor::load_internal( const JsonObject &obj, const std::string & )
{
    // Mandatory:
    max_range = obj.get_float( "max_range" );
    // Optional:
    min_range = obj.get_float( "min_range", 1.0f );
    allow_no_target = obj.get_bool( "allow_no_target", false );
    move_cost = obj.get_int( "move_cost", 150 );
    min_consider_range = obj.get_float( "min_consider_range", 0.0f );
    max_consider_range = obj.get_float( "max_consider_range", 200.0f );
}

std::unique_ptr<mattack_actor> leap_actor::clone() const
{
    return std::make_unique<leap_actor>( *this );
}

bool leap_actor::call( monster &z ) const
{
    if( !z.can_act() || !z.move_effects( false ) ) {
        return false;
    }

    std::vector<tripoint_bub_ms> options;
    auto target = z.move_target();
    float best_float = trigdist ? trig_dist( z.bub_pos(), target ) : square_dist( z.bub_pos(), target );
    if( best_float < min_consider_range || best_float > max_consider_range ) {
        return false;
    }

    // We wanted the float for range check
    // int here will make the jumps more random
    int best = std::numeric_limits<int>::max();
    if( !allow_no_target && z.attack_target() == nullptr ) {
        return false;
    }
    map &here = get_map();
    std::multimap<int, tripoint_bub_ms> candidates;
    for( const auto &candidate : here.points_in_radius( z.bub_pos(), max_range ) ) {
        if( candidate == z.bub_pos() ) {
            continue;
        }
        float leap_dist = trigdist ? trig_dist( z.bub_pos(), candidate ) :
                          square_dist( z.bub_pos(), candidate );
        if( leap_dist > max_range || leap_dist < min_range ) {
            continue;
        }
        int candidate_dist = rl_dist( candidate, target );
        if( candidate_dist >= best_float ) {
            continue;
        }
        candidates.emplace( candidate_dist, candidate );
    }
    for( const auto &candidate : candidates ) {
        const int &cur_dist = candidate.first;
        const tripoint_bub_ms &dest = candidate.second;
        if( cur_dist > best ) {
            break;
        }
        if( !z.sees( dest ) ) {
            continue;
        }
        if( !g->is_empty( dest ) ) {
            continue;
        }
        bool blocked_path = false;
        // check if monster has a clear path to the proposed point
        std::vector<tripoint_bub_ms> line = here.find_clear_path( z.bub_pos(), dest );
        auto prev_point = z.bub_pos();
        for( auto &i : line ) {
            if( here.impassable( i ) || here.obstructed_by_vehicle_rotation( prev_point, i ) ) {
                blocked_path = true;
                break;
            }
            prev_point = i;
        }
        // don't leap into water if you could drown (#38038)
        if( z.is_aquatic_danger( dest ) ) {
            blocked_path = true;
        }
        if( blocked_path ) {
            continue;
        }

        options.push_back( dest );
        best = cur_dist;
    }

    if( options.empty() ) {
        return false;    // Nowhere to leap!
    }

    z.moves -= move_cost;
    const auto chosen = random_entry( options );
    bool seen = g->u.sees( z ); // We can see them jump...
    z.setpos( chosen );
    seen |= g->u.sees( z ); // ... or we can see them land
    if( seen ) {
        add_msg( _( "The %s leaps!" ), z.name() );
    }

    return true;
}

std::unique_ptr<mattack_actor> mon_spellcasting_actor::clone() const
{
    return std::make_unique<mon_spellcasting_actor>( *this );
}

void mon_spellcasting_actor::load_internal( const JsonObject &obj, const std::string & )
{
    std::string sp_id;
    mandatory( obj, was_loaded, "spell_data", spell_data );
    self = spell_data.self;
    optional( obj, was_loaded, "monster_message", monster_message,
              //~ "<Monster Display name> cast <Spell Name> on <Target name>!"
              to_translation( "%1$s casts %2$s at %3$s!" ) );
}

void mon_spellcasting_actor::finalize()
{
    avatar fake_player;
    move_cost = spell_data.get_spell().casting_time( fake_player );
}

bool mon_spellcasting_actor::call( monster &mon ) const
{
    if( !mon.can_act() ) {
        return false;
    }

    if( !mon.attack_target() ) {
        // this is an attack. there is no reason to attack if there isn't a real target.
        return false;
    }

    const auto target = self ? mon.bub_pos() : mon.attack_target()->bub_pos();

    spell real_spell_data = spell_data.get_spell();
    real_spell_data.set_message( monster_message );
    std::string fx = real_spell_data.effect();
    // is the spell an attack that needs to hit the target?
    // examples of spells that don't: summons, teleport self
    const bool targeted_attack = fx == "target_attack" || fx == "projectile_attack" ||
                                 fx == "cone_attack" || fx == "line_attack";

    if( targeted_attack && rl_dist( mon.bub_pos(), target ) > real_spell_data.range() ) {
        return false;
    }

    std::string target_name;
    if( const Creature *target_monster = g->critter_at( target ) ) {
        target_name = target_monster->disp_name();
    }

    if( g->u.sees( target ) ) {
        add_msg( real_spell_data.message(), mon.disp_name(), real_spell_data.name(), target_name );
    }

    real_spell_data.cast_all_effects( mon, target );

    return true;
}

std::unique_ptr<mattack_actor> deployer_actor::clone() const
{
    return std::make_unique<deployer_actor>( *this );
}

void deployer_actor::load_internal( const JsonObject &obj, const std::string & )
{
    for( const JsonMember member : obj.get_object( "deployables" ) ) {
        const JsonObject jo = member.get_object();
        grenades[itype_id( member.name() )] = {
            _( jo.get_string( "message" ) ),
            jo.get_int( "chance" ),
            jo.get_float( "ammo_percentage" ),
            jo.get_int( "range" )
        };
    }
}

bool deployer_actor::call( monster &mon ) const
{
    if( !mon.can_act() ) {
        return false;
    }
    bool has_attack_target = mon.attack_target();
    has_attack_target = has_attack_target || ( !mon.friendly && mon.sees( g->u ) );
    if( !has_attack_target ) {
        // this is an attack. there is no reason to attack if there isn't a real target.
        return false;
    }

    int total_ammo = 0;
    for( const auto &ammo_entry : mon.type->starting_ammo ) {
        total_ammo += ammo_entry.second;
    }
    if( total_ammo == 0 ) {
        // Should never happen, but protect us from a div/0 if it does.
        return false;
    }

    // Find how much ammo we currently have to get the total ratio
    int curr_ammo = 0;
    for( const auto &amm : mon.ammo ) {
        curr_ammo += amm.second;
    }
    float rat = curr_ammo / static_cast<float>( total_ammo );

    weighted_float_list<itype_id> possible_attacks;
    for( const auto &amm : mon.ammo ) {
        if( amm.second > 0 && grenades.at( amm.first ).ammo_percentage >= rat ) {
            possible_attacks.add( amm.first, 1.0 / grenades.at( amm.first ).chance );
        }
    }
    if( possible_attacks.empty() ) {
        return false;
    }

    itype_id att = *possible_attacks.pick();

    std::vector<tripoint_bub_ms> empty_points_in_rad;

    auto points_in_rad = g->m.points_in_radius( mon.bub_pos(), grenades.at( att ).range );
    for( tripoint_bub_ms p : points_in_rad ) {
        if( g->is_empty( p ) ) {
            empty_points_in_rad.push_back( p );
        }
    }

    // Get our monster type
    const use_function *usage = att->get_use( "place_monster" );
    if( usage == nullptr ) {
        // Invalid bomb item usage, Toggle this special off so we stop processing
        add_msg( m_debug, "Invalid bomb item usage in deployer special for %s.", mon.name() );
        return false;
    }
    auto *actor = dynamic_cast<const place_monster_iuse *>( usage->get_actor_ptr() );
    if( actor == nullptr ) {
        // Invalid bomb item, Toggle this special off so we stop processing
        add_msg( m_debug, "Invalid bomb type in deployer special for %s.", mon.name() );
        return false;
    }

    const auto where = empty_points_in_rad[ rng( 0, empty_points_in_rad.size() - 1 ) ];

    if( monster *const hack = g->place_critter_at( actor->mtypeid, where ) ) {
        mon.ammo[att]--;
        hack->make_ally( mon );
        add_msg( m_bad, grenades.at( att ).message );
    }

    return true;
}

melee_actor::melee_actor()
{
    damage_max_instance = damage_instance::physical( 9, 0, 0, 0 );
    min_mul = 0.5f;
    max_mul = 1.0f;
    move_cost = 100;
}

melee_actor::~melee_actor() = default;

void melee_actor::load_internal( const JsonObject &obj, const std::string & )
{
    // Optional:
    if( obj.has_array( "damage_max_instance" ) ) {
        damage_max_instance = load_damage_instance( obj.get_array( "damage_max_instance" ) );
    } else if( obj.has_object( "damage_max_instance" ) ) {
        damage_max_instance = load_damage_instance( obj );
    }

    optional( obj, was_loaded, "min_mul", min_mul, 0.5f );
    optional( obj, was_loaded, "max_mul", max_mul, 1.0f );
    optional( obj, was_loaded, "move_cost", move_cost, 100 );
    optional( obj, was_loaded, "accuracy", accuracy, INT_MIN );
    optional( obj, was_loaded, "requires_grab", requires_grab, false );
    optional( obj, was_loaded, "max_range", max_range, 1.0f );
    optional( obj, was_loaded, "min_range", min_range, 1.0f );
    optional( obj, was_loaded, "throw_strength", throw_strength, 0.0f );

    optional( obj, was_loaded, "miss_msg_u", miss_msg_u,
              to_translation( "The %s lunges at you, but you dodge!" ) );
    optional( obj, was_loaded, "no_dmg_msg_u", no_dmg_msg_u,
              to_translation( "The %1$s bites your %2$s, but fails to penetrate armor!" ) );
    optional( obj, was_loaded, "hit_dmg_u", hit_dmg_u,
              to_translation( "The %1$s bites your %2$s!" ) );
    optional( obj, was_loaded, "bounce_msg_u", bounce_msg_u,
              to_translation( "The %s lunges at you, but bounces off the %2$s!" ) );
    optional( obj, was_loaded, "miss_msg_npc", miss_msg_npc,
              to_translation( "The %s lunges at <npcname>, but they dodge!" ) );
    optional( obj, was_loaded, "no_dmg_msg_npc", no_dmg_msg_npc,
              to_translation( "The %1$s bites <npcname>'s %2$s, but fails to penetrate armor!" ) );
    optional( obj, was_loaded, "hit_dmg_npc", hit_dmg_npc,
              to_translation( "The %1$s bites <npcname>'s %2$s!" ) );
    optional( obj, was_loaded, "bounce_msg_npc", bounce_msg_npc,
              to_translation( "The %s lunges at <npcname>, but bounces off the %2$s!" ) );

    if( obj.has_array( "body_parts" ) ) {
        for( JsonArray sub : obj.get_array( "body_parts" ) ) {
            const body_part bp = get_body_part_token( sub.get_string( 0 ) );
            const float prob = sub.get_float( 1 );
            body_parts.add_or_replace( bp, prob );
        }
    }

    if( obj.has_array( "effects" ) ) {
        for( JsonObject eff : obj.get_array( "effects" ) ) {
            effects.push_back( load_mon_effect_data( eff ) );
        }
    }
}

Creature *melee_actor::find_target( monster &z ) const
{
    if( !z.can_act() ) {
        return nullptr;
    }

    Creature *target = z.attack_target();
    if( target == nullptr || ( min_range > 1 && is_adjacent( z, *target ) ) ) {
        return nullptr;
    }

    if( max_range == 1 && !is_adjacent( z, *target ) ) {
        return nullptr;
    }

    int distance = rl_dist( z.bub_pos(), target->bub_pos() );
    if( distance < min_range || distance > max_range ) {
        return nullptr;
    }

    if( map_funcs::physical_floor_between( g->m, z.bub_pos(), target->bub_pos() ) ) {
        return nullptr;
    }

    return target;
}

bool melee_actor::call( monster &z ) const
{
    Creature *target = find_target( z );
    if( target == nullptr ) {
        return false;
    }

    if( requires_grab && !target->has_effect( effect_grabbed ) && !z.has_effect( effect_grabbing ) ) {
        return false;
    }

    z.mod_moves( -move_cost );

    add_msg( m_debug, "%s attempting to melee_attack %s", z.name(),
             target->disp_name() );

    auto prev_point = z.bub_pos();
    bool obstructed = false;
    for( auto &pnt : g->m.find_clear_path( z.bub_pos(), target->bub_pos() ) ) {
        if( g->m.obstructed_by_vehicle_rotation( prev_point, pnt ) ) {
            obstructed = true;
            if( one_in( 2 ) ) {
                pnt.x() = prev_point.x();
            } else {
                pnt.y() = prev_point.y();
            }
        }
        if( obstructed || g->m.impassable( pnt ) ) {
            target->add_msg_player_or_npc( m_neutral, bounce_msg_u, bounce_msg_npc, z.name(),
                                           g->m.obstacle_name( pnt ) );
            return true;
        }
        prev_point = pnt;
    }

    const int acc = accuracy >= 0 ? accuracy : static_cast<int>( z.get_melee() );
    int hitspread = target->deal_melee_attack( &z, dice( acc, 10 ) );

    if( hitspread < 0 || target->uncanny_dodge() ) {
        auto msg_type = target->is_avatar() ? m_warning : m_info;
        sfx::play_variant_sound( "mon_bite", "bite_miss", sfx::get_heard_volume( z.bub_pos(), 50 ),
                                 sfx::get_heard_angle( z.bub_pos() ) );
        target->add_msg_player_or_npc( msg_type, miss_msg_u, miss_msg_npc, z.name() );
        return true;
    }

    damage_instance damage = damage_max_instance;
    damage.add_damage( DT_BASH, z.get_bash_bonus() );
    damage.add_damage( DT_CUT, z.get_cut_bonus() );

    double multiplier = rng_float( min_mul, max_mul );
    damage.mult_damage( multiplier );

    const bodypart_str_id &bp_hit = body_parts.empty() ?
                                    target->select_body_part( &z, hitspread ) :
                                    convert_bp( *body_parts.pick() );

    dealt_damage_instance dealt_damage = target->deal_damage( &z, bp_hit.id(), damage );
    dealt_damage.bp_hit = bp_hit;

    int damage_total = dealt_damage.total_damage();
    add_msg( m_debug, "%s's melee_attack did %d damage", z.name(), damage_total );
    if( damage_total > 0 ) {
        on_damage( z, *target, dealt_damage );
    } else {
        sfx::play_variant_sound( "mon_bite", "bite_miss", sfx::get_heard_volume( z.bub_pos(), 50 ),
                                 sfx::get_heard_angle( z.bub_pos() ) );
        target->add_msg_player_or_npc( m_neutral, no_dmg_msg_u, no_dmg_msg_npc, z.name(),
                                       body_part_name_accusative( bp_hit ) );
    }
    // Deal radiation damage unless resisted/immune, bypass protection depending on if we broke through armor
    if( z.has_flag( MF_IRRADIATED ) ) {
        Character *ch = target->as_character();
        if( ch != nullptr ) {
            ch->irradiate( damage.total_damage(), damage_total > 0 );
        }
    }
    if( throw_strength > 0 && !target->has_flag( MF_IMMOBILE ) ) {
        auto msg_type = target->attitude_to( g->u ) == Attitude::A_FRIENDLY ? m_bad : m_neutral;
        target->add_msg_player_or_npc( msg_type,
                                       _( "The %s hits you with such a force that it sends you flying!" ),
                                       _( "The %s hits <npcname> with such a force that it sends them flying!" ),
                                       z.name() );
        // TODO: Make this parabolic
        g->fling_creature( target, coord_to_angle( z.bub_pos(), target->bub_pos() ),
                           throw_strength );
    }
    target->on_hit( &z, bp_hit.id() );
    return true;
}

// TODO: Remove after effect permanence change
#include "effect.h"
void melee_actor::on_damage( monster &z, Creature &target, dealt_damage_instance &dealt ) const
{
    if( target.is_player() ) {
        sfx::play_variant_sound( "mon_bite", "bite_hit", sfx::get_heard_volume( z.bub_pos(), 60 ),
                                 sfx::get_heard_angle( z.bub_pos() ) );
        sfx::do_player_death_hurt( dynamic_cast<player &>( target ), false );
    }
    auto msg_type = target.attitude_to( g->u ) == Attitude::A_FRIENDLY ? m_bad : m_neutral;
    const bodypart_str_id bp = dealt.bp_hit;
    target.add_msg_player_or_npc( msg_type, hit_dmg_u, hit_dmg_npc, z.name(),
                                  body_part_name_accusative( bp ) );

    for( const auto &eff : effects ) {
        if( x_in_y( eff.chance, 100 ) ) {
            const bodypart_str_id &affected_bp = eff.affect_hit_bp ? bp : convert_bp( eff.bp );
            target.add_effect( eff.id, time_duration::from_turns( eff.duration ), affected_bp );
            if( eff.permanent ) {
                target.get_effect( eff.id, affected_bp ).set_permanent();
            }
        }
    }
}

std::unique_ptr<mattack_actor> melee_actor::clone() const
{
    return std::make_unique<melee_actor>( *this );
}

bite_actor::bite_actor() = default;

void bite_actor::load_internal( const JsonObject &obj, const std::string &src )
{
    melee_actor::load_internal( obj, src );
    no_infection_chance = obj.get_int( "no_infection_chance", 14 );
}

void bite_actor::on_damage( monster &z, Creature &target, dealt_damage_instance &dealt ) const
{
    melee_actor::on_damage( z, target, dealt );
    if( target.has_effect( effect_grabbed ) && one_in( no_infection_chance - dealt.total_damage() ) ) {
        const bodypart_str_id &hit = dealt.bp_hit;
        if( target.has_effect( effect_bite, hit ) ) {
            target.add_effect( effect_bite, 40_minutes, hit );
        } else if( target.has_effect( effect_infected, hit ) ) {
            target.add_effect( effect_infected, 25_minutes, hit );
        } else {
            target.add_effect( effect_bite, 1_turns, hit );
        }
    }
    if( target.has_trait( trait_TOXICFLESH ) ) {
        z.add_effect( effect_poison, 5_minutes );
        z.add_effect( effect_badpoison, 5_minutes );
    }
}

std::unique_ptr<mattack_actor> bite_actor::clone() const
{
    return std::make_unique<bite_actor>( *this );
}

gun_actor::gun_actor() : description( _( "The %1$s fires its %2$s!" ) ),
    targeting_sound( _( "beep-beep-beep!" ) )
{
}

void gun_actor::load_internal( const JsonObject &obj, const std::string & )
{
    obj.read( "gun_type", gun_type, true );

    ammo_types.clear();
    if( obj.has_array( "ammo_type" ) ) {
        for( JsonValue ammo_entry : obj.get_array( "ammo_type" ) ) {
            const auto ammo_id = itype_id( ammo_entry.get_string() );
            if( !std::ranges::contains( ammo_types, ammo_id ) ) {
                ammo_types.push_back( ammo_id );
            }
        }
    } else if( obj.has_string( "ammo_type" ) ) {
        ammo_types.push_back( itype_id( obj.get_string( "ammo_type" ) ) );
    }

    if( obj.has_array( "fake_skills" ) ) {
        for( JsonArray cur : obj.get_array( "fake_skills" ) ) {
            fake_skills[skill_id( cur.get_string( 0 ) )] = cur.get_int( 1 );
        }
    }

    obj.read( "fake_str", fake_str );
    obj.read( "fake_dex", fake_dex );
    obj.read( "fake_int", fake_int );
    obj.read( "fake_per", fake_per );

    for( JsonArray mode : obj.get_array( "ranges" ) ) {
        if( mode.size() < 2 || mode.get_int( 0 ) > mode.get_int( 1 ) ) {
            obj.throw_error( "incomplete or invalid range specified", "ranges" );
        }
        ranges.emplace( std::make_pair<int, int>( mode.get_int( 0 ), mode.get_int( 1 ) ),
                        gun_mode_id( mode.size() > 2 ? mode.get_string( 2 ) : "" ) );
    }

    obj.read( "max_ammo", max_ammo );

    obj.read( "move_cost", move_cost );

    if( obj.read( "description", description ) ) {
        description = _( description );
    }
    if( obj.read( "failure_msg", failure_msg ) ) {
        failure_msg = _( failure_msg );
    }
    if( obj.read( "no_ammo_sound", no_ammo_sound ) ) {
        no_ammo_sound = _( no_ammo_sound );
    } else {
        no_ammo_sound = _( "Click." );
    }

    obj.read( "targeting_cost", targeting_cost );

    obj.read( "require_targeting_player", require_targeting_player );
    obj.read( "require_targeting_npc", require_targeting_npc );
    obj.read( "require_targeting_monster", require_targeting_monster );

    obj.read( "targeting_timeout", targeting_timeout );
    obj.read( "targeting_timeout_extend", targeting_timeout_extend );

    if( obj.read( "targeting_sound", targeting_sound ) ) {
        targeting_sound = _( targeting_sound );
    } else {
        targeting_sound = _( "Beep." );
    }

    assign( obj, "targeting_volume", targeting_volume );
    assign( obj, "targeting_volume_dB", targeting_volume );

    obj.read( "laser_lock", laser_lock );

    obj.read( "target_moving_vehicles", target_moving_vehicles );

    obj.read( "require_sunlight", require_sunlight );

    obj.read( "no_crits", no_crits );
}

void gun_actor::check( const mtype_id &src ) const
{
    if( !gun_type.is_valid() ) {
        throw JsonError( string_format( "item_id %s in gun actor for %s is invalid.", gun_type.str(),
                                        src.str() ) );
    }
}

std::unique_ptr<mattack_actor> gun_actor::clone() const
{
    return std::make_unique<gun_actor>( *this );
}

int gun_actor::get_max_range()  const
{
    int max_range = 0;
    for( const auto &e : ranges ) {
        max_range = std::max( std::max( max_range, e.first.first ), e.first.second );
    }
    return max_range;
}
namespace
{

auto find_target_vehicle( monster &z, int range ) -> std::optional<tripoint_bub_ms>
{
    const auto is_different_plane = []( const wrapped_vehicle & /*v*/, const monster & /*m*/ ) -> bool {
        return false;
    };

    map &here = get_map();
    bool found = false;
    tripoint_bub_ms aim_at;
    for( wrapped_vehicle &v : here.get_vehicles() ) {
        if( is_different_plane( v, z ) || v.v->velocity == 0 ) {
            continue;
        }

        bool found_controls = false;

        for( const vpart_reference &vp : v.v->get_avail_parts( "CONTROLS" ) ) {
            if( !z.sees( vp.pos() ) ) {
                continue;
            }

            int new_dist = rl_dist( z.bub_pos(), vp.pos() );
            if( new_dist <= range ) {
                aim_at = vp.pos();
                range = new_dist;
                found = true;
                found_controls = true;
            }
        }


        if( !found_controls ) {
            std::vector<tripoint_bub_ms> line = here.find_clear_path( z.bub_pos(), v.v->bub_ms_location() );
            auto prev_point = z.bub_pos();
            for( tripoint_bub_ms &i : line ) {
                if( !z.sees( i ) ||  here.floor_between( prev_point, i ) ) {
                    break;
                }
                optional_vpart_position vp = here.veh_at( i );
                if( vp && &vp->vehicle() == v.v ) {
                    int new_dist = rl_dist( z.bub_pos(), i );
                    if( new_dist <= range ) {
                        aim_at = i;
                        range = new_dist;
                        found = true;
                    }
                    break;
                }
                if( !here.is_transparent( i ) ) {
                    break;
                }
                prev_point = i;
            }
        }
    }
    if( found ) {
        return std::make_optional( aim_at );
    } else {
        return std::optional<tripoint_bub_ms>();
    }
}

} // namespace

bool gun_actor::call( monster &z ) const
{
    if( z.type->monster_weapon && z.has_effect( effect_monster_disarmed ) ) {
        return false;
    }
    /// common firing logic.
    /// @param target_critter can be nullptr if shooting at a vehicle (untargeted).
    auto attempt_shoot = [&]( const tripoint_bub_ms & aim_pos, Creature * target_critter ) {
        if( target_critter && z.attitude_to( *target_critter ) == Attitude::A_FRIENDLY ) { return false; }

        const int dist = rl_dist( z.bub_pos(), aim_pos );
        for( const auto &entry : ranges ) {
            if( dist >= entry.first.first && dist <= entry.first.second ) {
                // If target_critter is null, it's "untargeted" (vehicle), so we skip try_target.
                if( !target_critter || try_target( z, *target_critter ) ) {
                    shoot( z, aim_pos, entry.second );
                }
                return true;
            }
        }
        return false;
    };

    if( z.friendly ) {
        const int max_range = get_max_range();

        const item gun_item( gun_type );
        const bool has_trail = std::ranges::any_of( gun_item.ammo_effects(),
        []( const ammo_effect_str_id & ae ) { return ae->trail_field_type && ae->trail_field_type != fd_null; } );

        auto res = creature_functions::auto_find_hostile_target( z, { .range = max_range, .trail = has_trail, .area = 0 } );
        if( res ) {
            return attempt_shoot( res.value().get().bub_pos(), &res.value().get() );
        }
        if( const int hostiles = res.error(); hostiles > 0 && g->u.sees( z ) ) {
            add_msg( m_warning, vgettext( "Pointed in your direction, the %s emits an IFF warning beep.",
                                          "Pointed in your direction, the %s emits %d annoyed sounding beeps.",
                                          hostiles ), z.name(), hostiles );
        }
        return false;
    }

    Creature *target = z.attack_target();

    if( target && ( target->is_monster() || z.aggro_character ) && z.sees( *target ) ) {
        return attempt_shoot( target->bub_pos(), target );
    }
    if( target_moving_vehicles ) {
        if( const auto vehicle_pos = find_target_vehicle( z, get_max_range() ) ) {
            return attempt_shoot( *vehicle_pos, nullptr );
        }
    }
    return false;
}

bool gun_actor::try_target( monster &z, Creature &target ) const
{
    if( require_sunlight && !g->is_in_sunlight( z.bub_pos() ) ) {
        if( one_in( 3 ) && g->u.sees( z ) ) {
            add_msg( _( failure_msg ), z.name() );
        }
        return false;
    }

    const bool require_targeting = ( require_targeting_player && target.is_player() ) ||
                                   ( require_targeting_npc && target.is_npc() ) ||
                                   ( require_targeting_monster && target.is_monster() );
    const bool not_targeted = require_targeting && !z.has_effect( effect_targeted );
    const bool not_laser_locked = require_targeting && laser_lock &&
                                  !target.has_effect( effect_was_laserlocked );

    if( not_targeted || not_laser_locked ) {
        if( targeting_volume > 0_dB && !targeting_sound.empty() ) {
            sound_event se;
            se.origin = z.bub_pos();
            se.volume = units::to_decibel( targeting_volume );
            se.category = sounds::sound_t::alarm;
            se.description = _( targeting_sound );
            se.from_monster = true;
            se.monfaction = z.faction.id();
            sounds::sound( se );
        }
        if( not_targeted ) {
            z.add_effect( effect_targeted, time_duration::from_turns( targeting_timeout ) );
        }
        if( not_laser_locked ) {
            target.add_effect( effect_laserlocked, 5_turns );
            target.add_effect( effect_was_laserlocked, 5_turns );
            target.add_msg_if_player( m_warning,
                                      _( "You're not sure why you've got a laser dot on you…" ) );
        }

        z.moves -= targeting_cost;
        return false;
    }

    if( require_targeting ) {
        z.add_effect( effect_targeted, time_duration::from_turns( targeting_timeout_extend ) );
    }

    if( laser_lock ) {
        // To prevent spamming laser locks when the player can tank that stuff somehow
        target.add_effect( effect_was_laserlocked, 5_turns );
    }
    return true;
}

void gun_actor::shoot( monster &z, const tripoint_bub_ms &target, const gun_mode_id &mode,
                       int inital_recoil ) const
{
    z.moves -= move_cost;

    detached_ptr<item> gun = item::spawn( gun_type );
    gun->gun_set_mode( mode );

    const auto ammo_slot = !ammo_types.empty() ? ammo_types.front() : gun->ammo_default();
    const auto loaded_ammo = z.loaded_ammo_for_slot( ammo_slot );
    const auto ammo = loaded_ammo.is_empty() ? ammo_slot : loaded_ammo;
    if( ammo ) {
        gun->ammo_set( ammo, z.ammo[ammo] );
    }

    if( !gun->ammo_sufficient() ) {
        if( !no_ammo_sound.empty() ) {
            sound_event se;
            se.origin = z.bub_pos();
            se.volume = 60;
            se.category = sounds::sound_t::combat;
            se.description = _( no_ammo_sound );
            se.from_monster = true;
            se.monfaction = z.faction.id();
            sounds::sound( se );
        }
        return;
    }

    standard_npc tmp( _( "The " ) + z.name(), z.bub_pos(), {}, 8,
                      fake_str, fake_dex, fake_int, fake_per );
    tmp.set_fake( true );
    if( z.friendly ) {
        tmp.set_attitude( NPCATT_FOLLOW );
        tmp.set_fac( faction_id( "your_followers" ) );
    } else {
        tmp.set_attitude( NPCATT_KILL );
    }
    tmp.recoil = inital_recoil; // set inital recoil
    if( no_crits ) {
        tmp.toggle_trait( trait_NORANGEDCRIT );
    }

    for( const auto &pr : fake_skills ) {
        tmp.set_skill_level( pr.first, pr.second );
    }
    int qty = gun->gun_current_mode().qty;
    tmp.set_primary_weapon( std::move( gun ) );
    tmp.i_add( item::spawn( "UPS_off", calendar::turn, 1000 ) );

    if( g->u.sees( z ) ) {
        add_msg( m_warning, _( description ), z.name(), tmp.primary_weapon().tname() );
    }

    z.ammo[ammo] -= ranged::fire_gun( tmp, target, qty );
}
