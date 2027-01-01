// Monster movement code; essentially, the AI

#include "avatar.h"
#include "behavior/behavior.h"
#include "bionics.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catalua.h"
#include "catalua/catalua_coord.h"
#include "catalua_hooks.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "creature_tracker.h"
#include "debug.h"
#include "effect.h"
#include "game.h"
#include "game/monster_food_lure.h"
#include "game_constants.h"
#include "init.h"
#include "int_id.h"
#include "math/line.h"
#include "make_static.h"
#include "map/field.h"
#include "map/field_type.h"
#include "map/legacy_pathfinding.h"
#include "map/map.h"
#include "map/mapdata.h"
#include "map/utils/map_functions.h"
#include "map_iterator.h"
#include "mattack_common.h"
#include "messages.h"
#include "game/monfaction.h"
#include "monster.h" // IWYU pragma: associated
#include "game/monster_hallucination.h"
#include "behavior/monster_oracle.h"
#include "mtype.h"
#include "npc.h"
#include "options.h"
#include "pathfinding.h"
#include "pimpl.h"
#include "player.h"
#include "math/point.h"
#include "profile.h"
#include "rng.h"
#include "scent_map.h"
#include "sounds.h"
#include "utils/string_formatter.h"
#include "utils/string_id.h"
#include "math/tileray.h"
#include "translations.h"
#include "trap.h"
#include "type_id.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_position.h"

#include <algorithm>
#include <utility>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <ostream>
#include <ranges>
#include <string>
#include <unordered_map>
#include <unordered_set>

static const efftype_id effect_ai_waiting( "ai_waiting" );
static const efftype_id effect_bouldering( "bouldering" );
static const efftype_id effect_countdown( "countdown" );
static const efftype_id effect_docile( "docile" );
static const efftype_id effect_downed( "downed" );
static const efftype_id effect_dragging( "dragging" );
static const efftype_id effect_grabbed( "grabbed" );
static const efftype_id effect_harnessed( "harnessed" );
static const efftype_id effect_mon_mitosis( "mon_mitosis" );
static const efftype_id effect_no_sight( "no_sight" );
static const efftype_id effect_operating( "operating" );
static const efftype_id effect_pacified( "pacified" );
static const efftype_id effect_pushed( "pushed" );
static const efftype_id effect_stunned( "stunned" );
static const efftype_id effect_led_by_leash( "led_by_leash" );

static const itype_id itype_pressurized_tank( "pressurized_tank" );

static const species_id FUNGUS( "FUNGUS" );
static const species_id INSECT( "INSECT" );
static const species_id SPIDER( "SPIDER" );
static const species_id ZOMBIE( "ZOMBIE" );

static const std::string flag_AUTODOC_COUCH( "AUTODOC_COUCH" );

namespace
{

auto report_missing_lua_ai( const std::string &method ) -> void
{
    static auto warned = std::unordered_set<std::string> {};
    if( !warned.insert( method ).second ) {
        return;
    }
    debugmsg( "Lua monster AI function '%s' is not defined", method );
}

auto report_invalid_lua_ai_return( const std::string &method, const sol::object &value,
                                   sol::state &lua ) -> void
{
    static auto warned = std::unordered_set<std::string> {};
    if( !warned.insert( method ).second ) {
        return;
    }
    const auto type_name = get_luna_type( value );
    const auto raw_name = type_name.value_or(
                              std::string( sol::type_name( lua, value.get_type() ) ) );
    debugmsg( "Lua monster AI function '%s' returned %s, expected boolean or nil",
              method, raw_name );
}

auto run_lua_monster_ai( monster &mon ) -> bool
{
    const auto &lua_method = mon.type->lua_ai;
    if( !lua_method ) {
        return false;
    }

    auto *lua_state = DynamicDataLoader::get_instance().lua.get();
    if( lua_state == nullptr ) {
        return false;
    }

    sol::state &lua = lua_state->lua;
    sol::object ref = lua.globals()["game"]["monster_ai_functions"][*lua_method];
    if( ref.get_type() != sol::type::function ) {
        report_missing_lua_ai( *lua_method );
        return false;
    }

    auto func = ref.as<sol::protected_function>();
    sol::protected_function_result res = func( &mon );
    check_func_result( res );
    if( !res.valid() ) {
        return false;
    }

    const auto value = res.get<sol::object>();
    if( value.get_type() == sol::type::lua_nil ) {
        return false;
    }
    if( value.get_type() != sol::type::boolean ) {
        report_invalid_lua_ai_return( *lua_method, value, lua );
        return false;
    }

    return value.as<bool>();
}

} // namespace
static const std::string flag_LIQUID( "LIQUID" );

bool monster::is_wandering() const
{
    return ( goal == bub_pos() );
}

bool monster::is_immune_field( const field_type_id &fid ) const
{
    if( fid == fd_fungal_haze ) {
        return has_flag( MF_NO_BREATHE ) || type->in_species( FUNGUS );
    }
    if( fid == fd_fungicidal_gas ) {
        return !type->in_species( FUNGUS );
    }
    if( fid == fd_insecticidal_gas ) {
        return !type->in_species( INSECT ) && !type->in_species( SPIDER );
    }
    const field_type &ft = fid.obj();
    if( ft.has_fume ) {
        return has_flag( MF_NO_BREATHE );
    }
    if( ft.has_acid ) {
        return has_flag( MF_ACIDPROOF ) || flies();
    }
    if( ft.has_fire ) {
        return has_flag( MF_FIREPROOF );
    }
    if( ft.has_elec ) {
        return has_flag( MF_ELECTRIC );
    }
    if( ft.immune_mtypes.contains( type->id ) ) {
        return true;
    }
    // No specific immunity was found, so fall upwards
    return Creature::is_immune_field( fid );
}

bool monster::will_move_to( const tripoint_bub_ms &p ) const
{
    if( g->m.impassable( p ) ) {
        if( digging() ) {
            if( !g->m.has_flag( "BURROWABLE", p ) ) {
                return false;
            }
        } else if( !( can_climb() && map_funcs::can_climb_over( g->m, p ) ) ) {
            return false;
        }
    }

    if( ( !can_submerge() && !flies() ) && g->m.has_flag( TFLAG_DEEP_WATER, p ) ) {
        return false;
    }

    if( digs() && !g->m.ter( p )->is_diggable() && !g->m.has_flag( "BURROWABLE", p ) ) {
        return false;
    }

    if( has_flag( MF_AQUATIC ) && ( !g->m.has_flag( "SWIMMABLE", p ) ||
                                    g->m.veh_at( p ).part_with_feature( "BOARDABLE", true ) ) ) {
        return false;
    }

    if( has_flag( MF_SUNDEATH ) && g->is_in_sunlight( p ) ) {
        return false;
    }

    if( get_size() > creature_size::medium && g->m.has_flag_ter( TFLAG_SMALL_PASSAGE, p ) ) {
        return false; // if a large critter, can't move through tight passages
    }

    // Various avoiding behaviors.

    bool avoid_fire = has_flag( MF_AVOID_FIRE );
    bool avoid_fall = has_flag( MF_AVOID_FALL );
    bool avoid_simple = has_flag( MF_AVOID_DANGER_1 );
    bool avoid_complex = has_flag( MF_AVOID_DANGER_2 );
    /*
     * Because some avoidance behaviors are supersets of others,
     * we can cascade through the implications. Complex implies simple,
     * and simple implies fire and fall.
     * unfortunately, fall does not necessarily imply fire, nor the converse.
     */
    if( avoid_complex ) {
        avoid_simple = true;
    }
    if( avoid_simple ) {
        avoid_fire = true;
        avoid_fall = true;
    }

    // technically this will shortcut in evaluation from fire or fall
    // before hitting simple or complex but this is more explicit
    if( avoid_fire || avoid_fall || avoid_simple || avoid_complex ) {
        const ter_id target = g->m.ter( p );

        // Don't enter lava if we have any concept of heat being bad
        if( avoid_fire && target == t_lava ) {
            return false;
        }

        if( avoid_fall ) {
            // Don't throw ourselves off cliffs if we have a concept of falling
            if( !g->m.has_floor( p ) && !flies() ) {
                return false;
            }

            // Don't enter open pits ever unless tiny, can fly or climb well
            if( !( type->size == creature_size::tiny || can_climb() ) &&
                ( target == t_pit || target == t_pit_spiked || target == t_pit_glass ) ) {
                return false;
            }
        }

        // Some things are only avoided if we're not attacking
        if( attitude( &g->u ) != MATT_ATTACK ) {
            // Sharp terrain is ignored while attacking
            if( avoid_simple && g->m.has_flag( "SHARP", p ) &&
                !( type->size == creature_size::tiny || flies() ) ) {
                return false;
            }
        }

        const field &target_field = g->m.field_at( p );

        // Higher awareness is needed for identifying these as threats.
        if( avoid_complex ) {
            const trap &target_trap = g->m.tr_at( p );
            // Don't enter any dangerous fields
            if( is_dangerous_fields( target_field ) ) {
                return false;
            }
            // Don't step on any traps (if we can see)
            if( has_flag( MF_SEES ) && !target_trap.is_benign() && g->m.has_floor( p ) ) {
                return false;
            }
        }

        // Without avoid_complex, only fire and electricity are checked for field avoidance.
        if( avoid_fire && target_field.find_field( fd_fire ) ) {
            return false;
        }
        if( avoid_simple && target_field.find_field( fd_electricity ) ) {
            return false;
        }
    }

    return true;
}

bool monster::can_reach_to( const tripoint_bub_ms &p ) const
{
    const map &here = get_map();

    // This one needs explanation
    // Spawn logic calls `can_move_to` which calls this function.
    // The thing with spawn logic is that it tries to move monsters that are at -500 Z level
    //   which does not exist, to one of the existing Z levels.
    // Because there's obviously nothing outside of reality, the Z move fails,
    //   which leads to spawn logic failing to spawn anything.
    // This is why this exists.
    //                                                                   - DeltaEpsilon7787
    // TODO: FIX THIS DUMB ASS SHIT
    const bool is_moving_out_of_reality = !here.inbounds_z( bub_pos().z() );

    const bool is_z_move = p.z() != bub_pos().z();
    if( !is_z_move || is_moving_out_of_reality ) {
        return true;
    }

    const bool is_going_up = p.z() > bub_pos().z();
    const auto vp = here.veh_at( bub_pos() );
    if( is_going_up ) {
        const bool has_up_ramp = here.ramp_offset( vp, p + tripoint_below ) > 0;
        const bool has_stairs = here.has_flag( TFLAG_GOES_UP, bub_pos() );
        const bool can_fly_there = flies() && here.has_flag( TFLAG_NO_FLOOR, p );

        return has_up_ramp || has_stairs || can_fly_there;
    } else {
        const bool has_down_ramp = here.ramp_offset( vp, p + tripoint_above ) < 0;
        const bool has_stairs = here.has_flag( TFLAG_GOES_DOWN, bub_pos() );
        const bool can_fly_there = flies() && here.has_flag( TFLAG_NO_FLOOR, bub_pos() );

        return has_down_ramp || has_stairs || can_fly_there;
    }
}

bool monster::can_squeeze_to( const tripoint_bub_ms &p ) const
{
    map &m = get_map();

    return !m.obstructed_by_vehicle_rotation( bub_pos(), p );
}

bool monster::can_move_to( const tripoint_bub_ms &p ) const
{
    if( p == bub_pos() ) {
        return true;
    }
    return !has_effect( effect_grabbed ) && can_reach_to( p ) && will_move_to( p ) &&
           !has_flag( MF_STATIONARY );
}

void monster::set_dest( const tripoint_bub_ms &p )
{
    this->set_goal( p );
}

void monster::unset_dest()
{
    this->set_goal( bub_pos() );
}

// Move towards p for f more turns--generally if we hear a sound there
// "Stupid" movement; "if (wander_pos.x < posx) posx--;" etc.
// If a louder sound then current wander force is heard, head to that instead.
void monster::wander_to( const tripoint_bub_ms &p, int f )
{
    if( f > wandf ) {
        wander_pos = p;
        wandf = f;
    }
}

// Per-turn terrain LOS blocker cache.  This is keyed only by the current
// positions, and a true result means the real sight check can be rejected early.
// A false result is not visibility; callers still have to run Creature::sees().
//
// compute_monster_plans() seeds the engine of each plan from one game random
// number per game::monmove() call and the place of the monster in the list, so
// random rolls inside compute_plan() give the same results on any thread.
static auto terrain_los_cache_blocks_current_positions( const Creature &seer,
        const Creature &target ) -> bool
{
    return g->terrain_los_blocks_sight_between( seer.bub_pos(), target.bub_pos() );
}

float monster::rate_target( Creature &c, float best, bool smart, int precalc_dist ) const
{
    // Use caller-supplied distance when available to avoid
    // recomputing rl_dist_fast() for targets that already passed a guard.
    const auto d = precalc_dist >= 0 ? precalc_dist
                   : static_cast<int>( rl_dist_fast( bub_pos(), c.bub_pos() ) );
    if( d <= 0 ) {
        return FLT_MAX;
    }

    // Check a very common and cheap case first
    if( !smart && d >= best ) {
        return FLT_MAX;
    }

    if( terrain_los_cache_blocks_current_positions( *this, c ) ) {
        return FLT_MAX;
    }

    if( !sees( c ) ) {
        return FLT_MAX;
    }

    if( !smart ) {
        return int( d );
    }

    float power = c.power_rating();
    monster *mon = dynamic_cast< monster * >( &c );
    // Their attitude to us and not ours to them, so that bobcats won't get gunned down
    if( mon != nullptr && mon->attitude_to( *this ) == Attitude::A_HOSTILE ) {
        power += 2;
    }

    if( power > 0 ) {
        return int( d ) / power;
    }

    return FLT_MAX;
}

void monster::plan()
{
    apply_plan( compute_plan() );
}


monster_plan_t monster::compute_plan( const monster::compute_plan_context &ctx ) const
{
    ZoneScoped;

    // Thread-safe helpers: use pre-built snapshots when called from a worker
    // thread, falling back to g->all_monsters() / g->all_npcs() on the main
    // thread (ctx.monsters / ctx.npcs are null in that case).
    const auto for_each_monster = [&]( auto &&fn ) {
        if( ctx.monsters ) {
            for( monster *mp : *ctx.monsters ) {
                if( mp != nullptr && !mp->is_dead() ) {
                    fn( *mp );
                }
            }
        } else {
            for( monster &tmp : g->all_monsters() ) {
                if( !tmp.is_dead() ) {
                    fn( tmp );
                }
            }
        }
    };
    const auto for_each_npc = [&]( auto &&fn ) {
        if( ctx.npcs ) {
            for( npc *np : *ctx.npcs ) {
                if( np != nullptr && !np->is_dead() ) {
                    fn( *np );
                }
            }
        } else {
            for( npc &who : g->all_npcs() ) {
                if( !who.is_dead() ) {
                    fn( who );
                }
            }
        }
    };

    monster_plan_t result;
    // Initialise final-value fields from current monster state so a no-op
    // planning pass is a no-op in apply_plan as well.
    result.goal     = goal;
    result.anger    = anger;
    result.morale   = morale;
    result.friendly = friendly;
    result.wander_pos = wander_pos;
    result.wandf      = wandf;

    // Shadow mutable per-monster fields with locals.  All reads and writes
    // inside this function use these instead of the monster members.
    int local_anger   = anger;
    int local_morale  = morale;
    int local_friendly = friendly;
    tripoint_bub_ms local_goal = goal;
    auto local_goal_kind = monster_plan_goal_kind::none;
    auto *local_observed_target = static_cast<Creature *>( nullptr );
    auto local_observed_target_pos = tripoint_bub_ms::zero();

    const auto &factions = g->critter_tracker->factions();

    bool smart_planning = has_flag( MF_PRIORITIZE_TARGETS );
    Creature *target = nullptr;
    // A nemesis targets the player across the reality bubble.
    const auto max_sight_range = is_nemesis() ? g_max_view_distance :
                                 std::max( type->vision_day, type->vision_night );
    float dist = !smart_planning ? max_sight_range : 8.6f;
    bool fleeing = false;
    bool docile  = local_friendly != 0 && has_effect( effect_docile );
    bool waiting = has_effect( effect_ai_waiting );

    const bool angers_hostile_weak = type->has_anger_trigger( mon_trigger::HOSTILE_WEAK );
    const int  angers_hostile_near =
        type->has_anger_trigger( mon_trigger::HOSTILE_CLOSE ) ? 5 : 0;
    const int  angers_mating_season =
        type->has_anger_trigger( mon_trigger::MATING_SEASON ) ? 3 : 0;
    const int  angers_cub_threatened =
        type->has_anger_trigger( mon_trigger::PLAYER_NEAR_BABY ) ? 8 : 0;
    const int  fears_hostile_near =
        type->has_fear_trigger( mon_trigger::HOSTILE_CLOSE ) ? 5 : 0;

    // LOD Tier 1/2: skip the O(M²) faction-member scan for group morale and
    // swarming.  At 20–60 tiles these behaviours are not player-visible.
    // Tier 0 (full fidelity) runs the normal computation.
    bool group_morale = lod_tier <= lod_group_morale_max_tier && has_flag( MF_GROUP_MORALE ) &&
                        local_morale < type->morale;
    bool swarms       = lod_tier <= lod_group_morale_max_tier && has_flag( MF_SWARMS );
    auto mood   = attitude();

    // GAIN-B: call rate_target once.  It applies the terrain LOS blocker cache,
    // then runs the real sight check; player
    // visibility is determined by the rate_target return value (FLT_MAX = not visible).
    {
        ZoneScopedN( "cp_initial_target" );
        if( local_friendly == 0 && !waiting ) {
            const float player_dist = rate_target( g->u, dist, smart_planning );
            if( player_dist < FLT_MAX ) {
                dist    = player_dist;
                fleeing = fleeing || is_fleeing( g->u );
                target  = &g->u;
                if( dist <= 5 ) {
                    if( has_flag( MF_FACTION_MEMORY ) ) {
                        result.faction_angers.push_back( { mfaction_id( "player" ), angers_hostile_near } );
                    } else {
                        local_anger += angers_hostile_near;
                    }
                    if( angers_hostile_near ) {
                        // The engine of this plan, see the note above the LOS blocker cache.
                        if( x_in_y( local_anger, 100 ) ) {
                            result.aggro_triggers.push_back( "proximity" );
                        }
                    }
                    local_morale -= fears_hostile_near;
                    if( angers_mating_season > 0 ) {
                        bool mating_angry = false;
                        season_type season = season_of_year( calendar::turn );
                        for( auto &elem : type->baby_flags ) {
                            if( ( season == SUMMER && elem == "SUMMER" ) ||
                                ( season == WINTER && elem == "WINTER" ) ||
                                ( season == SPRING && elem == "SPRING" ) ||
                                ( season == AUTUMN && elem == "AUTUMN" ) ) {
                                mating_angry = true;
                                break;
                            }
                        }
                        if( mating_angry ) {
                            if( has_flag( MF_FACTION_MEMORY ) ) {
                                result.faction_angers.push_back(
                                { mfaction_id( "player" ), angers_mating_season } );
                            } else {
                                local_anger += angers_mating_season;
                            }
                            // The engine of this plan, see the note above the LOS blocker cache.
                            if( x_in_y( local_anger, 100 ) ) {
                                result.aggro_triggers.push_back( "mating season" );
                            }
                        }
                    }
                }
                if( angers_cub_threatened > 0 ) {
                    for_each_monster( [&]( monster & tmp ) {
                        if( type->baby_monster == tmp.type->id ) {
                            // Mirrors original plan(): dist is updated so subsequent
                            // target selection uses the baby-player distance.
                            dist = tmp.rate_target( g->u, dist, smart_planning );
                            if( dist <= 3 ) {
                                if( has_flag( MF_FACTION_MEMORY ) ) {
                                    result.faction_angers.push_back(
                                    { mfaction_id( "player" ), angers_cub_threatened } );
                                } else {
                                    local_anger += angers_cub_threatened;
                                }
                                local_morale += angers_cub_threatened / 2;
                                result.aggro_triggers.push_back( "threatening cub" );
                            }
                        }
                    } );
                }
                if( angers_cub_threatened > 0 ) {
                    for_each_monster( [&]( monster & tmp ) {
                        if( type->baby_monster == tmp.type->id ) {
                            // Mirrors original plan(): dist is updated so subsequent
                            // target selection uses the baby-player distance.
                            dist = tmp.rate_target( g->u, dist, smart_planning );
                            if( dist <= 3 ) {
                                if( has_flag( MF_FACTION_MEMORY ) ) {
                                    result.faction_angers.push_back(
                                    { mfaction_id( "player" ), angers_cub_threatened } );
                                } else {
                                    local_anger += angers_cub_threatened;
                                }
                                local_morale += angers_cub_threatened / 2;
                                result.aggro_triggers.push_back( "threatening cub" );
                            }
                        }
                    } );
                }
            }
        } else if( local_friendly != 0 && !docile && !waiting ) {
            for_each_monster( [&]( monster & tmp ) {
                if( tmp.friendly == 0 ) {
                    // P-4: distance cull — skip ray trace if target is out of range.
                    const int d_tmp = rl_dist( bub_pos(), tmp.bub_pos() );
                    if( d_tmp > max_sight_range ) {
                        return;
                    }
                    float rating = rate_target( tmp, dist, smart_planning, d_tmp );
                    if( rating < dist ) {
                        target = &tmp;
                        dist   = rating;
                    }
                }
            } );
        }
    } // cp_initial_target

    if( waiting ) {
        result.goal    = bub_pos();
        result.anger   = local_anger;
        result.morale  = local_morale;
        result.friendly = local_friendly;
        result.goal_kind = monster_plan_goal_kind::none;
        return result;
    }

    int valid_targets = ( target == nullptr ) ? 1 : 0;
    {
        ZoneScopedN( "cp_npc_targets" );
        for_each_npc( [&]( npc & who ) {
            auto faction_att = faction.obj().attitude( who.get_monster_faction() );
            if( faction_att == MFA_NEUTRAL || faction_att == MFA_FRIENDLY ) {
                return;
            }

            // P-4: distance cull.
            const int d_who = rl_dist( bub_pos(), who.bub_pos() );
            if( d_who > max_sight_range ) {
                return;
            }

            float rating = rate_target( who, dist, smart_planning, d_who );
            bool fleeing_from = is_fleeing( who );
            if( rating == dist && ( fleeing || attitude( &who ) == MATT_ATTACK ) ) {
                ++valid_targets;
                if( one_in( valid_targets ) ) {
                    target = &who;
                }
            }
            if( ( rating < dist && fleeing ) ||
                ( faction_att == MFA_HATE ) ||
                ( rating < dist && attitude( &who ) == MATT_ATTACK ) ||
                ( !fleeing && fleeing_from ) ) {
                target       = &who;
                dist         = rating;
                valid_targets = 1;
            }
            fleeing = fleeing || fleeing_from;
            if( rating <= 5 ) {
                if( has_flag( MF_FACTION_MEMORY ) ) {
                    result.faction_angers.push_back( { mfaction_id( "player" ), angers_hostile_near } );
                } else {
                    local_anger += angers_hostile_near;
                }
                local_morale -= fears_hostile_near;
                if( angers_mating_season > 0 ) {
                    bool mating_angry = false;
                    season_type season = season_of_year( calendar::turn );
                    for( auto &elem : type->baby_flags ) {
                        if( ( season == SUMMER && elem == "SUMMER" ) ||
                            ( season == WINTER && elem == "WINTER" ) ||
                            ( season == SPRING && elem == "SPRING" ) ||
                            ( season == AUTUMN && elem == "AUTUMN" ) ) {
                            mating_angry = true;
                            break;
                        }
                    }
                    if( mating_angry ) {
                        if( has_flag( MF_FACTION_MEMORY ) ) {
                            result.faction_angers.push_back(
                            { mfaction_id( "player" ), angers_mating_season } );
                        } else {
                            local_anger += angers_mating_season;
                        }
                        // The engine of this plan, see the note above the LOS blocker cache.
                        if( x_in_y( local_anger, 100 ) ) {
                            result.aggro_triggers.push_back( "mating season" );
                        }
                    }
                }
            }
        } );
    } // cp_npc_targets

    const auto actual_faction = local_friendly == 0 ? faction : mfaction_str_id( "player" );
    const auto &myfaction_iter = factions.find( actual_faction );
    if( myfaction_iter == factions.end() ) {
        DebugLog( DL::Error, DC::Game ) << disp_name() << " tried to find faction "
                                        << actual_faction.id().str()
                                        << " which wasn't loaded in game::monmove";
        swarms = false;
        group_morale = false;
    }

    {
        ZoneScopedN( "cp_faction_targets" );
        fleeing = fleeing || ( mood == MATT_FLEE );
        if( local_friendly == 0 ) {
            const auto process_sight = [&]( monster & mon ) {
                // P-4: distance cull.
                const int d_mon = rl_dist( bub_pos(), mon.bub_pos() );
                if( d_mon > max_sight_range ) {
                    return;
                }

                const float rating = rate_target( mon, dist, smart_planning, d_mon );
                if( rating == dist ) {
                    ++valid_targets;
                    if( one_in( valid_targets ) ) {
                        target = &mon;
                    }
                }
                if( rating < dist ) {
                    target       = &mon;
                    dist         = rating;
                    valid_targets = 1;
                }
                if( rating <= 5 ) {
                    if( has_flag( MF_FACTION_MEMORY ) ) {
                        result.faction_angers.push_back( { mon.faction, angers_hostile_near } );
                    } else {
                        local_anger += angers_hostile_near;
                    }
                    local_morale -= fears_hostile_near;
                }
            };

            if( ctx.faction_snap != nullptr && ctx.hostile_fac_map != nullptr ) {
                // Worker-thread path: pre-built hostile list + raw pointer snapshot.
                // Iterates only factions hostile to actual_faction; no per-call attitude lookups.
                const auto hmit = ctx.hostile_fac_map->find( actual_faction );
                if( hmit != ctx.hostile_fac_map->end() ) {
                    for( const auto &hostile_id : hmit->second ) {
                        const auto sit = ctx.faction_snap->find( hostile_id );
                        if( sit != ctx.faction_snap->end() ) {
                            std::ranges::for_each( sit->second, [&]( monster * mon_ptr ) {
                                if( mon_ptr != nullptr && !mon_ptr->is_dead() ) {
                                    process_sight( *mon_ptr );
                                }
                            } );
                        }
                    }
                }
            } else {
                // Main-thread fallback: iterate live faction map with weak_ptr.
                for( const auto &fac : factions ) {
                    const auto faction_att = faction.obj().attitude( fac.first );
                    if( faction_att == MFA_NEUTRAL || faction_att == MFA_FRIENDLY ) {
                        continue;
                    }
                    std::ranges::for_each( fac.second | std::views::values,
                    [&]( const weak_ptr_fast<monster> &weak ) {
                        const shared_ptr_fast<monster> shared = weak.lock();
                        if( shared ) {
                            process_sight( *shared );
                        }
                    } );
                }
            }
        }
    } // cp_faction_targets

    {
        ZoneScopedN( "cp_group_morale" );
        swarms = swarms && target == nullptr;
        if( group_morale || swarms ) {
            // P-FACTION: lambda so both the snapshot path (worker-safe) and the
            // weak_ptr path (main-thread fallback) share identical inner logic.
            const auto process_faction_member = [&]( monster & mon ) {
                // P-4: distance cull for swarm/morale checks.
                const int d_swarm = rl_dist( bub_pos(), mon.bub_pos() );
                if( d_swarm > max_sight_range ) {
                    return;
                }
                const float rating = rate_target( mon, dist, smart_planning, d_swarm );
                if( group_morale && rating <= 10 ) {
                    local_morale += 10 - static_cast<int>( rating );
                }
                if( swarms ) {
                    if( rating < 5 ) {
                        result.wander_pos.x() = bub_pos().x() * rng( 1, 3 ) - mon.bub_pos().x();
                        result.wander_pos.y() = bub_pos().y() * rng( 1, 3 ) - mon.bub_pos().y();
                        result.wandf        = 2;
                        result.wander_updated = true;
                        target = nullptr;
                    } else if( rating < FLT_MAX && rating > dist && wandf <= 0 ) {
                        target = &mon;
                        dist   = rating;
                    }
                }
            };

            if( ctx.faction_snap != nullptr ) {
                // Worker-thread path: raw pointer snapshot — no weak_ptr_fast::lock().
                const auto it = ctx.faction_snap->find( actual_faction );
                if( it != ctx.faction_snap->end() ) {
                    std::ranges::for_each( it->second, [&]( monster * mon_ptr ) {
                        if( mon_ptr != nullptr && !mon_ptr->is_dead() ) {
                            process_faction_member( *mon_ptr );
                        }
                    } );
                }
            } else {
                // Main-thread fallback: use the live faction map with weak_ptr.
                std::ranges::for_each( myfaction_iter->second | std::views::values,
                [&]( const weak_ptr_fast<monster> &weak ) {
                    const shared_ptr_fast<monster> shared = weak.lock();
                    if( shared ) {
                        process_faction_member( *shared );
                    }
                } );
            }
        }
    } // cp_group_morale

    if( docile ) {
        target = nullptr;
    }

    // LOGIC-4: if local_friendly is modified before this block in the future,
    // add a restore branch here.
    if( type->has_special_attack( "OPERATE" ) ) {
        if( has_effect( effect_operating ) ) {
            local_friendly = 100;
            for( auto critter : g->m.get_creatures_in_radius( bub_pos(), 6 ) ) {
                monster *mon = dynamic_cast<monster *>( critter );
                if( mon != nullptr && mon->type->in_species( ZOMBIE ) ) {
                    local_anger = 100;
                } else {
                    local_anger = 0;
                }
            }
        }
        // else: no restore needed — the original else-branch was always a no-op.
    }

    if( has_effect( effect_dragging ) ) {

        if( type->has_special_attack( "OPERATE" ) ) {
            bool found_path_to_couch = false;
            auto tmp_far( bub_pos() + point_rel_ms( 12, 12 ) );
            tripoint_bub_ms couch_loc;
            for( const auto &couch_pos :
                 g->m.find_furnitures_or_vparts_with_flag_in_radius( bub_pos(), 10,
                         flag_AUTODOC_COUCH ) ) {
                if( g->m.clear_path( bub_pos(), tripoint_bub_ms( couch_pos ), 10, 0, 100 ) ) {
                    if( rl_dist( bub_pos(), tripoint_bub_ms( couch_pos ) ) < rl_dist( bub_pos(), tmp_far ) ) {
                        tmp_far = tripoint_bub_ms( couch_pos );
                        found_path_to_couch = true;
                        couch_loc = tripoint_bub_ms( couch_pos );
                    }
                }
            }

            if( !found_path_to_couch ) {
                local_anger = 0;
                result.effects_to_remove.push_back( effect_dragging );
                local_goal_kind = monster_plan_goal_kind::none;
            } else {
                local_goal = couch_loc;
                local_goal_kind = monster_plan_goal_kind::none;
            }
        }

    } else if( target != nullptr ) {

        const auto dest = target->bub_pos();
        const auto att_to_target = attitude_to( *target );
        local_observed_target = target;
        local_observed_target_pos = dest;
        if( att_to_target == Attitude::A_HOSTILE && !fleeing ) {
            local_goal = dest;
            local_goal_kind = monster_plan_goal_kind::target_last_known;
        } else if( fleeing ) {
            const auto current_pos = bub_pos();
            const auto away = current_pos - dest;
            auto flee_goal = current_pos + away.xy();
            if( flies() ) {
                if( const auto preferred_z = type->preferred_z ) {
                    flee_goal.z() = *preferred_z;
                } else if( away.z() != 0 ) {
                    flee_goal.z() = current_pos.z() + away.z();
                } else {
                    flee_goal.z() = current_pos.z() + 1;
                }
            } else {
                flee_goal.z() = current_pos.z();
            }
            local_goal = flee_goal;
            local_goal_kind = monster_plan_goal_kind::none;
        }
        if( angers_hostile_weak && att_to_target != Attitude::A_FRIENDLY ) {
            int hp_per = target->hp_percentage();
            if( hp_per <= 70 ) {
                int anger_amount = 10 - ( hp_per / 10 );
                if( has_flag( MF_FACTION_MEMORY ) ) {
                    const monster *target_mon = target->as_monster();
                    if( target_mon != nullptr ) {
                        result.faction_angers.push_back( { target_mon->faction, anger_amount } );
                    } else if( target->is_player() || target->is_npc() ) {
                        result.faction_angers.push_back(
                        { mfaction_id( "player" ), anger_amount } );
                    }
                } else {
                    local_anger += anger_amount;
                }
                if( local_anger <= 40 ) {
                    // The engine of this plan, see the note above the LOS blocker cache.
                    if( x_in_y( local_anger, 100 ) ) {
                        result.aggro_triggers.push_back( "weakness" );
                    }
                }
            }
        }
    } else if( local_friendly > 0 && one_in( 3 ) ) {
        local_friendly--;
    } else if( local_friendly < 0 &&
               !terrain_los_cache_blocks_current_positions( *this, g->u ) &&
               sees( g->u ) ) {
        const auto allow_follow_player = local_goal == bub_pos();
        if( allow_follow_player && !has_flag( MF_PET_WONT_FOLLOW ) ) {
            if( rl_dist( bub_pos(), g->u.bub_pos() ) > 2 ) {
                local_goal = g->u.bub_pos();
                local_goal_kind = monster_plan_goal_kind::none;
            } else {
                local_goal = bub_pos(); // unset_dest
                local_goal_kind = monster_plan_goal_kind::none;
            }
        } else if( allow_follow_player ) {
            local_goal = bub_pos(); // unset_dest
            local_goal_kind = monster_plan_goal_kind::none;
        }
        const auto &u = g->u;
        const int distance_from_friend = rl_dist( bub_pos(), u.bub_pos() );
        if( distance_from_friend < 12 ) {
            const bool is_bonded = bonded_character_id == u.getID();
            const int rally_chance = ( is_bonded ) ? distance_from_friend * 3 : distance_from_friend * 2;
            const int morale_bonus = ( is_bonded ) ? 2 : 1;
            if( one_in( rally_chance ) ) {
                if( local_morale != type->morale ) {
                    local_morale += ( local_morale < type->morale ) ? morale_bonus : -1;
                }
                if( !has_flag( MF_FACTION_MEMORY ) && local_anger != type->agro ) {
                    local_anger += ( local_anger < type->agro ) ? 1 : -1;
                }
            }
        }
    }

    {
        ZoneScopedN( "cp_food_lure" );
        const auto busy = has_effect( effect_dragging ) ||
                          local_goal_kind == monster_plan_goal_kind::target_last_known ||
                          ( target != nullptr && fleeing );
        if( !busy && food_lure::seeks_food( *this ) ) {
            auto local_tiles = food_lure::lure_snapshot{};
            if( ctx.lure_tiles == nullptr ) {
                local_tiles = food_lure::collect_lure_tiles_near( g->m, *this, goal );
            }
            const auto &tiles = ctx.lure_tiles != nullptr ? *ctx.lure_tiles : local_tiles;
            const auto lure_goal = food_lure::pick_lure_goal( {
                .mon = *this,
                .tiles = tiles,
                .current_goal = goal,
                .full_search = food_lure::needs_full_search( *this, tiles, goal ),
            } );
            if( lure_goal ) {
                local_goal = *lure_goal;
                local_goal_kind = monster_plan_goal_kind::food;
            }
        }
    }

    if( has_effect( effect_led_by_leash ) && local_friendly != 0 ) {
        if( target != nullptr && rl_dist( g->u.bub_pos(), target->bub_pos() ) < 2 &&
            target->attitude_to( g->u ) == Attitude::A_HOSTILE && !fleeing ) {
            if( rl_dist( bub_pos(), g->u.bub_pos() ) > 5 ) {
                local_goal = g->u.bub_pos();
                local_goal_kind = monster_plan_goal_kind::none;
            }
        } else if( rl_dist( bub_pos(), g->u.bub_pos() ) > 1 ) {
            local_goal = g->u.bub_pos();
            local_goal_kind = monster_plan_goal_kind::none;
        } else {
            local_goal = bub_pos(); // unset_dest
            local_goal_kind = monster_plan_goal_kind::none;
        }
    }

    result.goal     = local_goal;
    result.goal_kind = local_goal_kind;
    result.observed_target = local_observed_target;
    result.observed_target_pos = local_observed_target_pos;
    result.anger    = local_anger;
    result.morale   = local_morale;
    result.friendly = local_friendly;

    return result;
}

void monster::apply_plan( const monster_plan_t &plan )
{
    // Target movement updates last-known position; it does not by itself mean
    // the monster's current movement path is broken.
    if( plan.goal_kind == monster_plan_goal_kind::target_last_known ) {
        const auto &here = get_map();
        if( here.inbounds( plan.goal ) ) {
            goal = plan.goal;
        }
    } else {
        // set_goal(bub_pos()) preserves unset_dest() semantics.
        set_goal( plan.goal );
    }
    heading_to_food = plan.goal_kind == monster_plan_goal_kind::food;

    // Apply stat changes.
    anger   = plan.anger;
    morale  = plan.morale;
    friendly = plan.friendly;

    // Apply wander state if planning updated it.
    if( plan.wander_updated ) {
        wander_pos = plan.wander_pos;
        wandf      = plan.wandf;
    }

    // Apply deferred effect removals.
    for( const efftype_id &eff : plan.effects_to_remove ) {
        remove_effect( eff );
    }

    // Apply deferred faction anger.
    for( const auto &fa : plan.faction_angers ) {
        add_faction_anger( fa.faction, fa.amount );
    }

    // Apply deferred character aggro triggers.
    for( const char *reason : plan.aggro_triggers ) {
        trigger_character_aggro( reason );
    }
}

/**
 * Method to make monster movement speed consistent in the face of staggering behavior and
 * differing distance metrics.
 * It works by scaling the cost to take a step by
 * how much that step reduces the distance to your goal.
 * Since it incorporates the current distance metric,
 * it also scales for diagonal vs orthogonal movement.
 **/
static float get_stagger_adjust( const tripoint &source, const tripoint &destination,
                                 const tripoint &next_step )
{
    if( source.z != next_step.z ) {
        return 1.0f;
    }

    // TODO: push this down into rl_dist
    const float initial_dist =
        trigdist ? trig_dist( source, destination ) : rl_dist( source, destination );
    const float new_dist =
        trigdist ? trig_dist( next_step, destination ) : rl_dist( next_step, destination );
    // If we return 0, it wil cancel the action.
    return std::max( 0.01f, initial_dist - new_dist );
}

/**
 * Returns true if the given square presents a possibility of drowning for the monster: it's deep water, it's liquid,
 * the monster can drown, and there is no boardable vehicle part present.
 */
bool monster::is_aquatic_danger( const tripoint_bub_ms &at_pos )
{
    return g->m.has_flag_ter( TFLAG_DEEP_WATER, at_pos ) && g->m.has_flag( flag_LIQUID, at_pos ) &&
           can_drown() && !g->m.veh_at( at_pos ).part_with_feature( "BOARDABLE", false );
}

bool monster::die_if_drowning( const tripoint_bub_ms &at_pos, const int chance )
{
    if( is_aquatic_danger( at_pos ) && one_in( chance ) ) {
        die( nullptr );
        if( g->u.sees( at_pos ) ) {
            add_msg( _( "The %s drowns!" ), name() );
        }
        return true;
    }
    return false;
}

// Determines the single action this monster intends to take this tick.
// Must NOT mutate *this; all writes are deferred to execute_action().
//
// Priority order matches the original move():
//   1) Hallucination death check
//   2) Special attacks
//   3) Early-exit guard checks (immobile, stunned, harness, etc.)
//   4) Movement: destination → candidate selection → action kind
monster_action_t monster::decide_action() const
{
    auto action = monster_action_t {};
    const auto pos = bub_pos();
    const auto hallucination = is_hallucination();
    const auto wandering = goal == pos;

    // (1) Hallucination: chance to vanish each tick.
    if( hallucination && one_in( monster_hallucination::expiry_one_in ) ) {
        action.kind = monster_action_kind::die;
        return action;
    }
    const auto pacified = has_effect( effect_pacified );

    // (2) [Special attacks are detected and fired as a side effect inside
    //     execute_action(), matching the original move() fall-through behaviour.
    //     decide_action() does NOT detect them; doing so caused an infinite loop
    //     because execute_action() returned without consuming moves when the
    //     special failed to fire, leaving moves > 0 for the next iteration.]

    // (3) Early-exit guard conditions — read-only; writes deferred to execute_action.

    if( moves < 0 ) {
        action.kind      = monster_action_kind::idle;
        action.move_cost = 0;
        return action;
    }

    // move_effects() is a write call; execute_action handles it.
    // We assume it will pass.  If it fails, execute_action discards this action.

    if( has_flag( MF_IMMOBILE ) || has_flag( MF_RIDEABLE_MECH ) ) {
        action.kind      = monster_action_kind::idle;
        action.move_cost = moves;
        return action;
    }

    if( has_effect( effect_stunned ) ) {
        action.kind      = monster_action_kind::stumble;
        action.move_cost = moves;
        return action;
    }

    if( has_effect( effect_ai_waiting ) ) {
        action.kind      = monster_action_kind::idle;
        action.move_cost = moves;
        return action;
    }

    // Vehicle harness / pet-in-moving-vehicle checks (reads only).
    // execute_action() handles the remove_effect(effect_harnessed) write.
    const auto vp = g->m.veh_at( pos );
    if( friendly != 0 && vp && vp->vehicle().is_moving() &&
        vp->vehicle().get_pet( vp->part_index() ) ) {
        action.kind      = monster_action_kind::idle;
        action.move_cost = moves;
        return action;
    }
    if( vp && has_effect( effect_harnessed ) ) {
        action.kind      = monster_action_kind::idle;
        action.move_cost = moves;
        return action;
    }

    // (4) Attitude check — read-only.
    if( wandering ) {
        auto current_attitude = MATT_NULL;
        {
            ZoneScopedN( "mon_decide_attitude" );
            current_attitude = attitude( nullptr );
        }
        if( current_attitude == MATT_IGNORE ||
            ( ( current_attitude == MATT_FOLLOW ||
                ( has_flag( MF_KEEP_DISTANCE ) && current_attitude != MATT_FLEE ) ) &&
              rl_dist( pos, goal ) <= type->tracking_distance ) ) {
            // Consume 100 moves and stumble; execute_action handles the writes.
            action.kind          = monster_action_kind::idle;
            action.move_cost     = 100;
            action.needs_stumble = true;
            return action;
        }
    }

    // (5) Destination determination — reads only.
    //     Path trimming (erase of front==pos() elements), path.clear(),
    //     repath_requested flag, and actual A* are all deferred to execute_action.
    const auto &here = g->m;
    auto destination = pos;

    {
        ZoneScopedN( "mon_decide_destination" );
        if( !wandering ) {
            // Simulate the path trimming without erasing: find the first element
            // that is not our current position.
            auto path_it = path.cbegin();
            while( path_it != path.cend() && *path_it == pos ) {
                ++path_it;
            }

            if( path_it == path.cend() ) {
                // Path is empty (or all-current-pos): go straight to goal.
                destination = goal;
            } else {
                auto candidate_dest = *path_it;
                if( !here.valid_move( pos, candidate_dest, true, true, true ) ) {
                    // Path is stale / blocked.  Signal execute_action to clear path and repath.
                    action.needs_repath = true;
                    destination         = pos; // no viable step; have_destination = false
                } else {
                    destination = candidate_dest;
                }
            }

            // Signal stale path/request state.  execute_action only routes from
            // no-step idle actions; a valid greedy step is taken directly.
            if( repath_requested && lod_tier <= 1 && !action.needs_repath ) {
                action.needs_repath = true;
            }
        } else {
            // Wandering: scent -> sound fall-backs (reads only).
            // LOD Tier 1: reduce scent-tracking frequency to save CPU.
            const auto do_scent = lod_tier == 0 ||
                                  ( to_turn<int>( calendar::turn ) + pos.x() + pos.y() ) % lod_coarse_scent_interval == 0;
            if( has_flag( MF_SMELLS ) && do_scent ) {
                // scent_move() is const -- reads scent map, returns a tripoint.
                // unset_dest() (a write) is deferred to execute_action.
                ZoneScopedN( "mon_decide_scent_move" );
                auto tmp = tripoint_bub_ms( scent_move() );
                if( tmp.x() != -1 ) {
                    destination = tmp;
                }
            }

            // wandf and friendly are both decremented in execute_action, so simulate
            // their post-decrement values for these checks.
            const auto effective_wandf = wandf > 0 ? wandf - 1 : 0;
            const auto effective_friendly = friendly > 0 ? friendly - 1 : friendly;
            if( effective_wandf > 0 && effective_friendly == 0 ) {
                // Follow sound as a fall-back (unset_dest write deferred).
                if( wander_pos != pos ) {
                    destination = wander_pos;
                }
            }
            // path.clear() deferred to execute_action.
        }
    }

    const auto have_destination = destination != pos;

    // pathed_to_goal: true if the effective path front and back confirm we are
    // on a valid A*-computed route.
    auto pathed_to_goal = false;
    if( !wandering && !path.empty() ) {
        auto path_first = path.cbegin();
        while( path_first != path.cend() && *path_first == pos ) {
            ++path_first;
        }
        if( path_first != path.cend() &&
            *path_first == destination &&
            path.back() == goal ) {
            pathed_to_goal = true;
        }
    }

    // -----------------------------------------------------------------------
    // (6) Candidate selection — reads only.
    //     shove_vehicle() is a write; deferred to execute_action.
    // -----------------------------------------------------------------------
    const auto can_open_doors = has_flag( MF_CAN_OPEN_DOORS );
    const auto is_stumbling = has_flag( MF_STUMBLES );
    const auto can_bash = bash_skill() > 0;
    const auto can_attack_mon = has_flag( MF_ATTACKMON );
    const auto can_push_mon = has_flag( MF_PUSH_MON );
    const auto stationary = has_flag( MF_STATIONARY );

    auto next_step = tripoint_bub_ms::zero();
    auto has_next_step = false;

    if( have_destination ) {
        ZoneScopedN( "mon_decide_candidates" );
        const auto distance_to_target = trig_dist( pos, destination );
        auto candidates = std::vector<tripoint> {};
        if( pathed_to_goal ) {
            candidates.push_back( destination.raw() );
        } else {
            candidates = squares_closer_to( pos.raw(), destination.raw() );
        }

        for( const auto &can_raw : candidates ) {
            auto candidate = tripoint_bub_ms( can_raw );
            // rare scenario when monster is on the border of the map
            if( !here.inbounds( candidate ) ) {
                continue;
            }

            auto via_ramp = false;
            auto ramp_offset = tripoint_zero;
            if( here.ramp_offset( pos, candidate ) > 0 ) {
                via_ramp = true;
                candidate.z() = pos.z() + 1;
                ramp_offset = tripoint_below;
            } else if( here.ramp_offset( pos, candidate ) < 0 ) {
                via_ramp = true;
                candidate.z() = pos.z() - 1;
                ramp_offset = tripoint_above;
            }

            auto can_z_move = true;
            const auto is_z_move = candidate.z() != pos.z();
            if( is_z_move ) {
                auto can_z_attack = true;
                if( !here.valid_move( pos, candidate, false, true, via_ramp ) ) {
                    can_z_move   = false;
                    can_z_attack = false;
                }

                if( can_z_move && candidate.z() > pos.z() && !( via_ramp || flies() ) &&
                    ( !can_climb() || !here.has_floor_or_support( candidate ) ) ) {
                    can_z_move = false;
                }

                if( !can_z_move &&
                    pos.x() / ( SEEX * 2 ) == candidate.x() / ( SEEX * 2 ) &&
                    pos.y() / ( SEEY * 2 ) == candidate.y() / ( SEEY * 2 ) ) {
                    const auto &upper = candidate.z() > pos.z() ? candidate : pos;
                    const auto &lower = candidate.z() > pos.z() ? pos : candidate;
                    if( g->m.has_flag( TFLAG_GOES_DOWN, upper ) &&
                        g->m.has_flag( TFLAG_GOES_UP, lower ) ) {
                        can_z_move = true;
                    }
                }

                if( !can_z_attack ) {
                    continue;
                }
            }

            if( !can_z_move ) {
                continue;
            }

            auto bad_choice = false;

            const auto *critter_here = g->critter_at( candidate, hallucination );
            if( critter_here != nullptr ) {
                const auto att = attitude_to( *critter_here );
                if( att == Attitude::A_HOSTILE ) {
                    // When attacking an adjacent enemy, we're direct.
                    next_step     = candidate;
                    has_next_step = true;
                    action.target = const_cast<Creature *>( critter_here );
                    break;
                } else if( att == Attitude::A_FRIENDLY &&
                           ( critter_here->is_player() || critter_here->is_npc() ) ) {
                    continue; // Friendly-firing the player or an NPC is illegal.
                } else if( !can_attack_mon && !can_push_mon ) {
                    continue; // Non-hostile monster in the way; not pushy.
                }
                bad_choice = true;
            }

            // Openable door?
            if( can_open_doors &&
                here.can_open_door( this, candidate, !here.is_outside( pos ) ) ) {
                next_step     = candidate;
                has_next_step = true;
                continue;
            }

            // shove_vehicle() is a write -- deferred to execute_action.

            if( !pathed_to_goal && ( !can_move_to( candidate ) || !can_squeeze_to( candidate ) ) ) {
                if( !can_bash ) {
                    continue;
                }
                if( wandering && destination == wander_pos ) {
                    continue;
                }
                const auto estimate = here.bash_rating( bash_estimate( candidate ), candidate );
                bool enemy_above = false;
                const auto *critter_above = g->critter_at( candidate + tripoint_above, hallucination );
                if( here.inbounds_z( candidate.z() + 1 ) && critter_above != nullptr ) {
                    const auto att = attitude_to( *critter_above );
                    if( att == Attitude::A_HOSTILE && sees( candidate + tripoint_above ) ) {
                        enemy_above = true;
                    }
                }
                if( estimate <= 0 && !enemy_above ) {
                    continue;
                }
                if( estimate < 5 ) {
                    bad_choice = true;
                }
            }

            auto switch_chance = 0.0f;
            const auto progress =
                distance_to_target - trig_dist( candidate + ramp_offset, destination );
            switch_chance += progress * 2;
            if( progress > 0 && ( !has_next_step || x_in_y( progress, switch_chance ) ) ) {
                next_step     = candidate;
                has_next_step = true;
                if( !is_stumbling && ( !bad_choice || pathed_to_goal ) ) {
                    break;
                }
            }
        }
    }

    // -----------------------------------------------------------------------
    // (7) Build the action descriptor from the selected step.
    // -----------------------------------------------------------------------
    {
        ZoneScopedN( "mon_decide_action_kind" );
        if( has_next_step ) {
            action.dest           = next_step;
            action.stagger_adjust = get_stagger_adjust( pos.raw(), destination.raw(), next_step.raw() );

            // Determine action kind by what occupies next_step.
            // Re-use action.target if set by the hostile-break in the candidate loop —
            // avoids a redundant critter_at lookup for the attack case.
            const auto *critter_here = action.target != nullptr
                                       ? action.target
                                       : g->critter_at( next_step, hallucination );
            if( !pacified && critter_here != nullptr &&
                attitude_to( *critter_here ) == Attitude::A_HOSTILE ) {
                action.kind   = monster_action_kind::attack;
                action.target = const_cast<Creature *>( critter_here );
            } else if( !pacified && can_open_doors &&
                       here.can_open_door( this, next_step, !here.is_outside( pos ) ) ) {
                action.kind = monster_action_kind::open_door;
            } else if( !pacified && can_bash && !can_move_to( next_step ) ) {
                action.kind = monster_action_kind::bash;
            } else if( !pacified && critter_here != nullptr &&
                       attitude_to( *critter_here ) != Attitude::A_HOSTILE &&
                       can_push_mon ) {
                action.kind = monster_action_kind::push;
            } else if( stationary ) {
                // Stationary monsters can't move but can take any other action, unlike MF_IMMOBILE
                action.kind = monster_action_kind::idle;
                action.move_cost     = 100;
            } else {
                action.kind = monster_action_kind::move;
            }
        } else {
            // No viable step: stumble in place (matches original else branch).
            action.kind          = monster_action_kind::idle;
            action.move_cost     = 100;
            action.needs_stumble = true;
        }
    }

    return action;
}

// execute_action() -- write pass
// Applies all mutations deferred from decide_action().
// process_triggers() and map::creature_in_field() are the CALLER'S
// responsibility; they are NOT invoked here.
void monster::execute_action( const monster_action_t &action )
{
    auto resolved_action = action;

    // wandf decrement — unconditional, matching the first line of old move().
    if( wandf > 0 ) {
        wandf--;
    }

    // Hallucination death — triggered by decide_action returning kind=die.
    if( resolved_action.kind == monster_action_kind::die ) {
        die( nullptr );
        return;
    }

    // Pre-move mutations (behavior oracle, special attacks, floor, drowning,
    // move_effects) that happen before the movement execution.
    map &here = g->m;

    std::string beh_action;
    {
        ZoneScopedN( "mon_execute_behavior" );
        behavior::monster_oracle_t oracle( this );
        behavior::tree goals;
        goals.add( type->get_goals() );
        beh_action = goals.tick( &oracle );
    }
    // The monster can consume objects it stands on.
    if( beh_action == "consume_items" &&
        ( !has_effect( effect_mon_mitosis ) || hp < type->hp * 3 ) ) {
        ZoneScopedN( "mon_execute_consume_items" );
        if( g->u.sees( *this ) ) {
            add_msg( _( "The %s flows around the objects on the floor and they are quickly dissolved!" ),
                     name() );
        }
        static const auto volume_per_hp = 250_ml;
        for( auto &elem : g->m.i_at( bub_pos() ) ) {
            hp += elem->volume() / volume_per_hp;
            if( has_flag( MF_ABSORBS_SPLITS ) && !has_effect( effect_mon_mitosis ) ) {
                while( hp / 2 > type->hp ) {
                    monster *const spawn = g->place_critter_around( type->id, bub_pos(), 1 );
                    if( !spawn ) {
                        break;
                    }
                    hp -= type->hp;
                    hp *= 0.75;
                    add_effect( effect_mon_mitosis, 1_minutes );
                    spawn->hp *= 0.75;
                    spawn->add_effect( effect_mon_mitosis, 1_minutes );
                    spawn->make_ally( *this );
                    if( g->u.sees( *this ) ) {
                        add_msg( _( "The %s splits in two!" ), name() );
                    }
                }
            }
        }
        g->m.i_clear( bub_pos() );
    }

    // Record position before moving (for dragging update at end).
    auto drag_to = abs_pos();

    const auto pacified = has_effect( effect_pacified );

    // Special attacks: fire any ready specials, then fall through to movement.
    //     This matches the original move() behaviour where specials were a side
    //     effect and the monster still moved in the same tick.  Pulling specials
    //     out into a separate action kind (with an early return) caused an infinite
    //     loop: if all call()s failed the cooldown was never reset, decide_action()
    //     saw cooldown==0 again next iteration, and moves were never consumed.
    // The budget is consumed on read. use_special_attack() sets it, but monster::move() is the
    // only place that clears it, and monsters without lua_ai reach execute_action() without
    // going through move() at all -- see the use_direct_monster_move branch in game::monmove.
    // Clearing here keeps the flag from latching and silently barring that monster from ever
    // using a special attack again, whichever path reaches this block.
    const auto budget_spent = std::exchange( special_attack_spent, false );
    if( !pacified && !is_hallucination() && !budget_spent &&
        !type->special_attacks.empty() && !special_attacks.empty() ) {
        ZoneScopedN( "mon_execute_special_attacks" );
        auto spec_list = std::vector<const std::pair<const std::string, mtype_special_attack> *> {};
        spec_list.reserve( type->special_attacks.size() );
        for( const auto &sp_type : type->special_attacks ) {
            const auto it = special_attacks.find( sp_type.first );
            if( it != special_attacks.end() &&
                it->second.enabled && it->second.cooldown == 0 ) {
                spec_list.push_back( &sp_type );
            }
        }
        auto sp_atk_used = false;
        // The same guard use_special_attack() holds, so an on-hit or attitude callback that
        // reaches back into Lua cannot fire a second attack from inside this one.
        dispatching_special_attack = true;
        const auto restore = on_out_of_scope( [this]() { dispatching_special_attack = false; } );
        while( !sp_atk_used && !spec_list.empty() ) {
            const auto spec_iter = spec_list.size() == 1 ? 0 :
                                   rng( 0, static_cast<int>( spec_list.size() ) - 1 );
            const auto &sp_type = spec_list[spec_iter];
            if( sp_type->second->call( *this ) ) {
                sp_atk_used = true;
            } else {
                spec_list.erase( spec_list.begin() + spec_iter );
                continue;
            }
            if( special_attacks.contains( sp_type->first ) ) {
                reset_special( sp_type->first );
            }
        }
    }
    // Fall through: execute the movement action regardless of whether a special fired.

    // Dragging foe / nursebot.
    auto *dragged_foe = static_cast<player *>( nullptr );
    {
        ZoneScopedN( "mon_execute_drag_setup" );
        dragged_foe = find_dragged_foe();
        nursebot_operate( dragged_foe );
    }

    // Floor / drowning / moves-negative guards.
    if( !flies() && g->m.has_flag( TFLAG_NO_FLOOR, bub_pos() ) ) {
        ZoneScopedN( "mon_execute_floor_trap" );
        g->m.creature_on_trap( *this, false );
        if( is_dead() ) {
            return;
        }
    }

    if( die_if_drowning( bub_pos(), 10 ) ) {
        return;
    }

    if( moves < 0 ) {
        return;
    }

    // Eating comes before move_effects so that a monster caught in a trap keeps eating.
    if( food_lure::process_feeding( *this ) ) {
        moves = 0;
        return;
    }

    // move_effects — may prevent movement this tick.
    // TODO: Move this to attack_at/move_to/etc. functions
    bool attacking = false;
    {
        ZoneScopedN( "mon_execute_move_effects" );
        if( !move_effects( attacking ) ) {
            moves = 0;
            return;
        }
    }

    // Friendly decrement — runs unconditionally here so idle-path exits
    //     (ai_waiting, immobile, no-viable-step, etc.) also age the counter,
    //     matching the original move() where this preceded the ai_waiting return.
    if( friendly > 0 ) {
        --friendly;
    }

    // Movement execution phase.
    auto dest = resolved_action.dest;

    const auto reclassify_destination = [&]() {
        resolved_action.target = nullptr;
        resolved_action.stagger_adjust = get_stagger_adjust( bub_pos().raw(),
                                         dest.raw(), dest.raw() );

        const Creature *critter_here = g->critter_at( dest, is_hallucination() );
        if( !pacified && critter_here != nullptr &&
            attitude_to( *critter_here ) == Attitude::A_HOSTILE ) {
            resolved_action.kind = monster_action_kind::attack;
            resolved_action.target = const_cast<Creature *>( critter_here );
        } else if( !pacified && has_flag( MF_CAN_OPEN_DOORS ) &&
                   here.can_open_door( this, dest, !here.is_outside( bub_pos() ) ) ) {
            resolved_action.kind = monster_action_kind::open_door;
        } else if( !pacified && bash_skill() > 0 && !can_move_to( dest ) ) {
            resolved_action.kind = monster_action_kind::bash;
        } else if( !pacified && critter_here != nullptr &&
                   attitude_to( *critter_here ) != Attitude::A_HOSTILE &&
                   has_flag( MF_PUSH_MON ) ) {
            resolved_action.kind = monster_action_kind::push;
        } else if( has_flag( MF_STATIONARY ) ) {
            resolved_action.kind = monster_action_kind::idle;
            resolved_action.move_cost = 100;
        } else {
            resolved_action.kind = monster_action_kind::move;
        }
    };

    auto route_attempted = false;
    const auto try_repath = [&]() -> bool {
        if( !resolved_action.needs_repath ||
            is_wandering() ||
            lod_tier > 1 )
        {
            return false;
        }
        route_attempted = true;
        // Consume the pending route request here, where it is actually handled;
        // an empty route below re-arms it via !route_attempted.
        this->repath_requested = false;
        ZoneScopedN( "mon_execute_repath" );
        std::vector<tripoint_bub_ms> maybe_new_path;
        if( get_option<bool>( "USE_LEGACY_PATHFINDING" ) )
        {
            ZoneScopedN( "mon_execute_route_legacy" );
            auto pf_settings = get_legacy_pathfinding_settings_avoiding_hazards();
            maybe_new_path = g->m.route( bub_pos(), goal, pf_settings,
                                         get_legacy_path_avoid() );
        } else
        {
            ZoneScopedN( "mon_execute_route_pf" );
            auto pair = get_pathfinding_pair();
            maybe_new_path = Pathfinding::route( bub_pos(), goal,
                                                 pair.first, pair.second );
        }
        assert( maybe_new_path.empty() ? true : maybe_new_path.back() == this->goal );
        if( maybe_new_path.empty() )
        {
            path.clear();
            return false;
        }
        path = maybe_new_path;
        auto path_it = path.cbegin();
        while( path_it != path.cend() && *path_it == bub_pos() )
        {
            ++path_it;
        }
        if( path_it == path.cend() )
        {
            return false;
        }
        {
            ZoneScopedN( "mon_execute_repath_reclassify" );
            dest = *path_it;
            resolved_action.dest = dest;
            reclassify_destination();
        }
        return true;
    };

    // Idle / stumble actions (immobile, stunned, ai_waiting, attitude-stumble,
    //     no-viable-step).  These are checked AFTER move_effects to preserve the
    //     original ordering.
    if( resolved_action.kind == monster_action_kind::idle ) {
        if( resolved_action.needs_repath && try_repath() ) {
            // A route supplied an executable step; continue into movement.
        } else {
            moves -= resolved_action.move_cost;
            if( resolved_action.needs_stumble ) {
                stumble();
            }
            if( resolved_action.needs_repath && !is_wandering() ) {
                this->path.clear();
                this->repath_requested = !route_attempted;
            }
            return;
        }
    }

    if( resolved_action.kind == monster_action_kind::stumble ) {
        stumble();
        moves = 0;
        return;
    }

    // Vehicle harness handling (including the remove_effect write).
    {
        const auto vp2        = g->m.veh_at( bub_pos() );
        const bool harness_part = static_cast<bool>(
                                      vp2.part_with_feature( "ANIMAL_CTRL", true ) );
        if( friendly != 0 && vp2 && vp2->vehicle().is_moving() &&
            vp2->vehicle().get_pet( vp2->part_index() ) ) {
            moves = 0;
            return;
        } else if( vp2 && has_effect( effect_harnessed ) ) {
            moves = 0;
            return;
        } else if( !harness_part && has_effect( effect_harnessed ) ) {
            remove_effect( effect_harnessed );
        }
    }

    const auto immediate_action =
        rl_dist( bub_pos(), resolved_action.dest ) <= 1 &&
        ( resolved_action.kind == monster_action_kind::attack ||
          resolved_action.kind == monster_action_kind::open_door ||
          resolved_action.kind == monster_action_kind::bash ||
          resolved_action.kind == monster_action_kind::push );

    if( !immediate_action && !path.empty() ) {
        ZoneScopedN( "mon_execute_path_trim" );
        const auto path_it = std::ranges::find_if( path, [&]( const tripoint_bub_ms & p ) {
            return p != bub_pos();
        } );
        path.erase( path.begin(), path_it );
    }

    // Facing direction update.
    {
        const auto new_d( dest.xy() - bub_pos().xy() );
        if( !tile_iso ) {
            if( new_d.x() < 0 ) {
                facing = FD_LEFT;
            } else if( new_d.x() > 0 ) {
                facing = FD_RIGHT;
            }
        } else {
            if( new_d.y() <= 0 && new_d.x() <= 0 ) {
                facing = FD_LEFT;
            }
            if( new_d.x() >= 0 && new_d.y() >= 0 ) {
                facing = FD_RIGHT;
            }
        }
    }

    // Wandering branch writes: unset_dest and path.clear().
    if( is_wandering() ) {
        this->unset_dest();
        this->path.clear();
    }

    // repath_requested is intentionally NOT cleared here: move/attack/bash
    // actions never consult it, so an unconditional clear would drop a pending
    // route request on a turn where greedy movement merely succeeded. The
    // request must survive until the monster is blocked, so that the
    // no-viable-step idle can convert it into a real route. try_repath()
    // consumes it when it actually re-routes.

    // Shove vehicle at the chosen destination (was inline in the candidate
    //      loop in old move(); now runs once for the chosen step).
    //      remote_destination = monster's movement goal (may be many tiles away);
    //      nearby_destination = the immediate step being taken (action.dest).
    if( resolved_action.kind == monster_action_kind::move ) {
        ZoneScopedN( "mon_execute_shove_vehicle" );
        shove_vehicle( goal, dest );
    }

    // Execute the chosen action.
    const bool can_open_doors = has_flag( MF_CAN_OPEN_DOORS );
    bool did_something = false;

    switch( resolved_action.kind ) {
        case monster_action_kind::attack: {
            ZoneScopedN( "mon_execute_attack_at" );
            did_something = !pacified && attack_at( dest );
            break;
        }
        case monster_action_kind::open_door: {
            ZoneScopedN( "mon_execute_open_door" );
            if( !pacified && can_open_doors ) {
                did_something = is_hallucination()
                                ? move_to( dest, false, false, resolved_action.stagger_adjust )
                                : here.open_door( this, dest, !here.is_outside( bub_pos() ) );
            }
            break;
        }
        case monster_action_kind::bash: {
            ZoneScopedN( "mon_execute_bash_at" );
            did_something = !pacified && bash_at( dest );
            break;
        }
        case monster_action_kind::push: {
            ZoneScopedN( "mon_execute_push_to" );
            did_something = !pacified && push_to( dest, 0, 0 );
            break;
        }
        case monster_action_kind::move: {
            ZoneScopedN( "mon_execute_move_to" );
            did_something = move_to( dest, false, false, resolved_action.stagger_adjust );
            break;
        }
        default:
            break;
    }

    if( !did_something ) {
        moves -= 100; // Prevent infinite loops.
        this->repath_requested = true;
    }

    // Dragging update.
    if( has_effect( effect_dragging ) && dragged_foe != nullptr ) {
        ZoneScopedN( "mon_execute_drag_update" );
        if( !dragged_foe->has_effect( effect_grabbed ) ) {
            dragged_foe = nullptr;
            remove_effect( effect_dragging );
        } else {
            const auto drag_to_bub = abs_to_bub( drag_to );
            if( drag_to_bub != bub_pos() && g->critter_at( drag_to_bub ) == nullptr ) {
                dragged_foe->setpos( drag_to );
            }
        }
    }

    // Leash check.
    if( has_effect( effect_led_by_leash ) ) {
        if( rl_dist( bub_pos(), g->u.bub_pos() ) > 8 ) {
            remove_effect( effect_led_by_leash );
            add_msg( m_info, _( "You lose hold of a leash." ) );
        }
    }
}

// move() wrapper: thin shim over decide_action / execute_action.
// General movement.
// Currently, priority goes:
// 1) Special Attack
// 2) Sight-based tracking
// 3) Scent-based tracking
// 4) Sound-based tracking
void monster::move()
{
    // Each action gets one special attack, whether Lua or the stock scheduler spends it.
    clear_special_attack_budget();
    const auto pre_lua_pos = bub_pos();
    const auto pre_lua_moves = moves;
    if( run_lua_monster_ai( *this ) ) {
        if( moves == pre_lua_moves && bub_pos() == pre_lua_pos ) {
            moves = std::max( 0, moves - 100 );
        }
        return;
    }
    plan();
    monster_action_t action = decide_action();
    execute_action( action );
}
player *monster::find_dragged_foe()
{
    // Make sure they're actually dragging someone.
    if( !dragged_foe_id.is_valid() || !has_effect( effect_dragging ) ) {
        dragged_foe_id = character_id();
        return nullptr;
    }

    // Dragged critters may die or otherwise become invalid, which is why we look
    // them up each time. Luckily, monsters dragging critters is relatively rare,
    // so this check should happen infrequently.
    player *dragged_foe = g->critter_by_id<player>( dragged_foe_id );

    if( dragged_foe == nullptr ) {
        // Target no longer valid.
        dragged_foe_id = character_id();
        remove_effect( effect_dragging );
    }

    return dragged_foe;
}

// Nursebot surgery code
void monster::nursebot_operate( player *dragged_foe )
{
    // No dragged foe, nothing to do.
    if( dragged_foe == nullptr ) {
        return;
    }

    // Nothing to do if they can't operate, or they don't think they're dragging.
    if( !( type->has_special_attack( "OPERATE" ) && has_effect( effect_dragging ) ) ) {
        return;
    }

    if( rl_dist( bub_pos(), goal ) == 1 && !g->m.has_flag_furn_or_vpart( flag_AUTODOC_COUCH, goal ) &&
        !has_effect( effect_operating ) ) {
        if( dragged_foe->has_effect( effect_grabbed ) && !has_effect( effect_countdown ) &&
            ( g->critter_at( goal ) == nullptr || g->critter_at( goal ) == dragged_foe ) ) {
            add_msg( m_bad, _( "The %1$s slowly but firmly puts %2$s down onto the autodoc couch." ), name(),
                     dragged_foe->disp_name() );

            dragged_foe->setpos( goal );

            // There's still time to get away
            add_effect( effect_countdown, 2_turns );
            add_msg( m_bad, _( "The %s produces a syringe full of some translucent liquid." ), name() );
        } else if( g->critter_at( goal ) != nullptr && has_effect( effect_dragging ) ) {
            sound_event se;
            se.origin = bub_pos();
            se.volume = 60;
            se.category = sounds::sound_t::electronic_speech;
            se.from_monster = true;
            se.description = string_format(
                                 _( "a soft robotic voice say, \"Please step away from the autodoc, this patient needs immediate care.\"" ) );
            se.monfaction = faction.id();
            sounds::sound( se );
            // TODO: Make it able to push NPC/player
            push_to( goal, 4, 0 );
        }
    }
    if( get_effect_dur( effect_countdown ) == 1_turns && !has_effect( effect_operating ) ) {
        if( dragged_foe->has_effect( effect_grabbed ) ) {

            const bionic_collection &collec = *dragged_foe->my_bionics;
            const int index = rng( 0, collec.size() - 1 );
            const bionic &target_cbm = collec[index];

            //8 intelligence*4 + 8 first aid*4 + 3 computer *3 + 4 electronic*1 = 77
            const float adjusted_skill = static_cast<float>( 77 ) - std::min( static_cast<float>( 40 ),
                                         static_cast<float>( 77 ) - static_cast<float>( 77 ) / static_cast<float>( 10.0 ) );

            g->u.uninstall_bionic( target_cbm, *this, *dragged_foe, adjusted_skill );

            dragged_foe->remove_effect( effect_grabbed );
            remove_effect( effect_dragging );
            dragged_foe_id = character_id();

        }
    }
}

// footsteps will determine how loud a monster's normal movement is
// and create a sound in the monsters location when they move
// Values converted from tiles to dB
void monster::footsteps( const tripoint_bub_ms &p )
{
    if( is_hallucination() || made_footstep ) {
        return;
    }
    made_footstep = true;
    short volume = 52; // same as player's footsteps
    if( flies() ) {
        // Flying monsters don't have footsteps!
        // Skip them.
        return;
    }
    if( digging() ) {
        // Digging: +12dB
        volume = 64;
    }
    // Sound is wierd. +8dB is perceived by humans as being roughly 2x as loud, but is not 2x the pressure
    switch( type->size ) {
        case creature_size::tiny:
            volume -= 12;
            break;
        case creature_size::small:
            volume -= 6;
            break;
        case creature_size::medium:
            break;
        case creature_size::large:
            // Perceived as 2x as loud
            volume += 8;
            break;
        case creature_size::huge:
            // Perceived as 4x as loud
            volume += 16;
            break;
        default:
            break;
    }
    if( has_flag( MF_LOUDMOVES ) ) {
        // Loud fella, +12dB
        volume += 12;
    }
    if( volume == 0 ) {
        return;
    }
    const std::string &desc = type->get_footsteps();
    const mfaction_str_id &monster_faction = this->faction.id();
    sound_event se;
    se.origin = p;
    se.volume = volume;
    se.category = sounds::sound_t::movement;
    se.movement_noise = true;
    se.description = desc;
    se.from_monster = true;
    se.from_npc = false;
    se.from_player = false;
    se.monfaction = monster_faction;

    sounds::sound( se );
    return;
}

tripoint_bub_ms monster::scent_move() const
{
    const auto pos = bub_pos();
    const auto &here = g->m;

    // TODO: Remove when scentmap is 3D
    if( std::abs( pos.z() - g->get_levz() ) > SCENT_MAP_Z_REACH ) {
        return { -1, -1, INT_MIN };
    }

    const auto &tracked_scents = type->scents_tracked;
    const auto &ignored_scents = type->scents_ignored;

    auto bestsmell = 10; // Squares with smell 0 are not eligible targets.
    auto smell_threshold = 200; // Squares at or above this level are ineligible.
    if( has_flag( MF_KEENNOSE ) ) {
        bestsmell = 1;
        smell_threshold = 400;
    }

    auto next = tripoint_bub_ms( -1, -1, pos.z() );
    const auto current_smell = g->scent.get( pos );
    if( current_smell <= 0 ) {
        return next;
    }

    const auto fleeing = is_fleeing( g->u );
    if( fleeing ) {
        bestsmell = current_smell;
    }

    if( ( !fleeing && ( current_smell < bestsmell || current_smell > smell_threshold ) ) ||
        ( fleeing && bestsmell == 0 ) ) {
        return next;
    }

    const auto player_scent = g->u.get_type_of_scent();
    const auto ignore_player_scent = !fleeing && is_pet() && has_flag( MF_PET_WONT_FOLLOW );
    const auto can_smell_scent_type = [&]( const scenttype_id & type_scent ) -> bool {
        auto right_scent = false;
        if( !tracked_scents.empty() )
        {
            right_scent = tracked_scents.contains( type_scent );
        }
        if( !type_scent.is_empty() )
        {
            const auto &receptive_species = type_scent->receptive_species;
            right_scent = right_scent || std::ranges::any_of( type->species,
            [&]( const species_id & species ) {
                return receptive_species.contains( species );
            } );
        }
        if( !ignored_scents.empty() && ignored_scents.contains( type_scent ) )
        {
            right_scent = false;
        }
        if( ignore_player_scent && type_scent == player_scent )
        {
            right_scent = false;
        }
        return right_scent;
    };

    if( !can_smell_scent_type( g->scent.get_type( pos ) ) ) {
        return next;
    }
    const auto can_bash = bash_skill() > 0;
    auto smoves = std::array<tripoint_bub_ms, 27> {};
    auto smove_count = size_t{ 0 };
    for( const auto &dest : here.points_in_radius( pos, 1, SCENT_MAP_Z_REACH ) ) {
        const auto smell = g->scent.get( dest );
        if( ( !fleeing && smell < bestsmell ) || ( fleeing && smell > bestsmell ) ) {
            continue;
        }

        const auto type_scent = g->scent.get_type( dest );
        if( !can_smell_scent_type( type_scent ) ) {
            continue;
        }
        if( here.valid_move( pos, dest, can_bash, true ) &&
            // Waterbound monsters can only smell you if you're in deep water.
            ( !has_flag( MF_AQUATIC ) || here.is_divable( dest ) ) &&
            ( ( can_move_to( dest ) && !here.obstructed_by_vehicle_rotation( pos, dest ) ) ||
              ( dest == g->u.bub_pos() ) ||
              ( can_bash && here.is_bashable( dest ) &&
                here.bash_rating( bash_estimate( dest ), dest ) > 0 ) ) ) {
            if( ( !fleeing && smell > bestsmell ) || ( fleeing && smell < bestsmell ) ) {
                smove_count = 0;
                smoves[smove_count++] = dest;
                bestsmell = smell;
            } else if( ( !fleeing && smell == bestsmell ) || ( fleeing && smell == bestsmell ) ) {
                smoves[smove_count++] = dest;
            }
        }
    }

    if( smove_count == 0 ) {
        return next;
    }

    const auto selected = smove_count == 1 ? size_t{ 0 } :
                          static_cast<size_t>( rng( 0, static_cast<int>( smove_count ) - 1 ) );
    return smoves[selected];
}

int monster::calc_movecost( const tripoint_bub_ms &f, const tripoint_bub_ms &t ) const
{
    int movecost = 0;

    const int source_cost = g->m.move_cost( f );
    const int dest_cost = g->m.move_cost( t );
    // Flying monsters ignore terrain cost, but have increased cost for moving up and decreased cost for moving down.
    if( flies() ) {
        if( f.z() == t.z() ) {
            movecost = 100;
        } else if( t.z() < f.z() ) {
            // Moving down -> .75x faster
            movecost = 75;
        } else {
            // Moving up -> 4x slower
            movecost = 400;
        }
    } else if( digging() && g->m.ter( t )->is_diggable() ) {
        // Digging monsters ignore terrain cost when moving into diggable terrain, but not when moving out of it.
        movecost = 100;
    } else if( swims() ) {
        // Swimming monsters move super fast in water
        if( g->m.has_flag( "SWIMMABLE", f ) ) {
            movecost += 25;
        } else {
            movecost += 50 * g->m.move_cost( f );
        }
        if( g->m.has_flag( "SWIMMABLE", t ) ) {
            movecost += 25;
        } else {
            movecost += 50 * g->m.move_cost( t );
        }
    } else if( can_submerge() ) {
        // No-breathe monsters have to walk underwater slowly
        if( g->m.has_flag( "SWIMMABLE", f ) ) {
            movecost += 250;
        } else {
            movecost += 50 * g->m.move_cost( f );
        }
        if( g->m.has_flag( "SWIMMABLE", t ) ) {
            movecost += 250;
        } else {
            movecost += 50 * g->m.move_cost( t );
        }
        movecost /= 2;
    } else if( climbs() ) {
        if( g->m.has_flag( "CLIMBABLE", f ) ) {
            movecost += 150;
        } else {
            movecost += 50 * g->m.move_cost( f );
        }
        if( g->m.has_flag( "CLIMBABLE", t ) ) {
            movecost += 150;
        } else {
            movecost += 50 * g->m.move_cost( t );
        }
        movecost /= 2;
    } else {
        movecost = ( ( 50 * source_cost ) + ( 50 * dest_cost ) ) / 2.0;
    }

    // A pet led by a leash keeps pace with the player, with an extra bonus to catch up if it falls behind too much.
    // Only applies if the destination gets them closer to the player.
    if( has_effect( effect_led_by_leash ) &&
        rl_dist( f, g->u.bub_pos() ) > rl_dist( t, g->u.bub_pos() ) ) {
        // Turns needed to cross a flat tile
        const auto player_time = g->u.run_cost( 100 ) / static_cast<float>( std::max( g->u.get_speed(),
                                 1 ) );
        const auto pet_time = 100.0f / std::max( get_speed(), 1 );
        if( pet_time > player_time ) {
            movecost = static_cast<int>( movecost * player_time / pet_time );
        }
        if( rl_dist( f, g->u.bub_pos() ) > 4 ) {
            movecost /= 2;
        }
        // A cost of zero would cancel the move
        movecost = std::max( movecost, 1 );
    }

    return movecost;
}

int monster::calc_climb_cost( const tripoint_bub_ms &f, const tripoint_bub_ms &t ) const
{
    if( flies() ) {
        return 100;
    }

    if( climbs() && !g->m.has_flag( TFLAG_NO_FLOOR, t ) ) {
        const int diff = g->m.climb_difficulty( f );
        if( diff <= 10 ) {
            return 150;
        }
    }

    return 0;
}

/*
 * Return points of an area extending 1 tile to either side and
 * (maxdepth) tiles behind basher.
 */
static std::vector<tripoint_bub_ms> get_bashing_zone( const tripoint_bub_ms &bashee,
        const tripoint_bub_ms &basher,
        int maxdepth )
{
    std::vector<tripoint_bub_ms> direction;
    direction.push_back( bashee );
    direction.push_back( basher );
    // Draw a line from the target through the attacker.
    std::vector<tripoint_bub_ms> path = continue_line( direction, maxdepth );
    // Remove the target.
    path.insert( path.begin(), basher );
    std::vector<tripoint_bub_ms> zone;
    // Go ahead and reserve enough room for all the points since
    // we know how many it will be.
    zone.reserve( 3 * maxdepth );
    tripoint_bub_ms previous = bashee;
    for( const auto &p : path ) {
        std::vector<point> swath = squares_in_direction( previous.xy().raw(), p.xy().raw() );
        for( point q : swath ) {
            zone.emplace_back( point_bub_ms( q ), bashee.z() );
        }

        previous = p;
    }
    return zone;
}

bool monster::bash_at( const tripoint_bub_ms &p )
{
    if( p.z() != bub_pos().z() ) {
        // TODO: Remove this
        return false;
    }

    //Hallucinations can't bash stuff.
    if( is_hallucination() ) {
        return false;
    }

    // Don't bash if a friendly monster is standing there
    monster *target = g->critter_at<monster>( p );
    if( target != nullptr && attitude_to( *target ) == Attitude::A_FRIENDLY ) {
        return false;
    }

    bool try_bash = !can_move_to( p ) || one_in( 3 );
    if( !try_bash ) {
        return false;
    }

    // Tamed monsters won't wreck your stuff.
    bool can_bash = g->m.is_bashable( p ) && bash_skill() > 0 && !is_pet();
    if( !can_bash ) {
        return false;
    }

    map &here = get_map();

    bool is_obstructed_by_ter_furn = here.impassable_ter_furn( p );
    bool is_obstructed_by_veh = here.veh_at( p ).obstacle_at_part().has_value();
    bool is_obstructed = is_obstructed_by_ter_furn || is_obstructed_by_veh;
    bool is_flat_ground = here.has_flag( "ROAD", p ) || here.has_flag( "FLAT", p );

    if( !is_obstructed && is_flat_ground ) {
        bool can_bash_ter = g->m.is_bashable_ter( p );
        bool try_bash_ter = one_in( 50 );
        if( !( can_bash_ter && try_bash_ter ) ) {
            return false;
        }
    }

    int bashskill = group_bash_skill( p );
    // Non-aquatic enemies currently in deep water bash less effectively.
    if( here.is_divable( bub_pos() ) && !has_flag( MF_AQUATIC ) ) {
        bashskill *= 0.5;
    }
    g->m.bash( p, bashskill );
    moves -= 100;
    return true;
}

int monster::bash_estimate( const tripoint_bub_ms &target ) const
{
    return group_bash_skill( target );
}

int monster::bash_skill() const
{
    return type->bash_skill;
}

int monster::group_bash_skill( const tripoint_bub_ms &target ) const
{
    if( !has_flag( MF_GROUP_BASH ) ) {
        return bash_skill();
    }
    int bashskill = 0;

    // pileup = more bash skill, but only help bashing mob directly in front of target
    const int max_helper_depth = 5;
    const std::vector<tripoint_bub_ms> bzone = get_bashing_zone( target, bub_pos(), max_helper_depth );

    for( const auto &candidate : bzone ) {
        // Drawing this line backwards excludes the target and includes the candidate.
        std::vector<tripoint_bub_ms> path_to_target = line_to( target, candidate, 0, 0 );
        bool connected = true;
        monster *mon = nullptr;
        for( const tripoint_bub_ms &in_path : path_to_target ) {
            // If any point in the line from zombie to target is not a cooperating zombie,
            // it can't contribute.
            mon = g->critter_at<monster>( in_path );
            if( !mon ) {
                connected = false;
                break;
            }
            monster &helpermon = *mon;
            if( !helpermon.has_flag( MF_GROUP_BASH ) || helpermon.is_hallucination() ) {
                connected = false;
                break;
            }
        }
        if( !connected || !mon ) {
            continue;
        }
        // If we made it here, the last monster checked was the candidate.
        monster &helpermon = *mon;
        // Contribution falls off rapidly with distance from target.
        bashskill += helpermon.bash_skill() / std::max( rl_dist( candidate, target ), 1 );
    }

    return bashskill;
}

bool monster::attack_at( const tripoint_bub_ms &p )
{
    if( has_flag( MF_PACIFIST ) ) {
        return false;
    }
    if( p.z() != bub_pos().z() && !map_funcs::physical_clear_path( {
    .m = get_map(),
        .from = bub_pos(),
        .to = p,
        .range = rl_dist( bub_pos(), p ),
        .cost_min = 0,
        .cost_max = 100,
        .require_clear_path = false,
    } ) ) {
        return false;
    }

    if( p == g->u.bub_pos() ) {
        melee_attack( g->u );
        return true;
    }

    if( const auto mon_ = g->critter_at<monster>( p, is_hallucination() ) ) {
        monster &mon = *mon_;

        // Don't attack yourself.
        if( &mon == this ) {
            return false;
        }

        // With no melee dice, we can't attack, but we had to process until here
        // because hallucinations require no melee dice to destroy.
        if( type->melee_dice <= 0 ) {
            return false;
        }

        auto attitude = attitude_to( mon );
        // MF_ATTACKMON == hulk behavior, whack everything in your way
        if( attitude == Attitude::A_HOSTILE || has_flag( MF_ATTACKMON ) ) {
            melee_attack( mon );
            return true;
        }

        return false;
    }

    npc *const npc_ = g->critter_at<npc>( p );
    if( npc_ && type->melee_dice > 0 ) {
        // For now we're always attacking NPCs that are getting into our
        // way. This is consistent with how it worked previously, but
        // later on not hitting allied NPCs would be cool.
        npc_->on_attacked( *this ); // allow NPC hallucination to be one shot by monsters
        melee_attack( *npc_ );
        return true;
    }

    // Nothing to attack.
    return false;
}

static tripoint_bub_ms find_closest_stair( const tripoint_bub_ms &near_this,
        const ter_bitflags stair_type )
{
    map &here = get_map();
    for( const tripoint_bub_ms &candidate : closest_points_first( near_this, 10 ) ) {
        if( here.has_flag( stair_type, tripoint_bub_ms( candidate ) ) ) {
            return candidate;
        }
    }
    // we didn't find it
    return near_this;
}

bool monster::move_to( const tripoint_bub_ms &p, bool force, bool step_on_critter,
                       const float stagger_adjustment )
{
    const auto hook_results = cata::run_hooks(
                                  "on_monster_try_move",
    [ &, this]( sol::table & params ) {
        params["monster"] = this;
        params["from"] = cata::detail::lua_coords::to_lua( bub_pos() );
        params["to"] = cata::detail::lua_coords::to_lua( p );
        params["force"] = force;
    } );
    const auto can_move = hook_results.get_or( "allowed", true );
    if( !can_move ) {
        return false;
    }

    const bool on_ground = !digging() && !flies();

    const bool z_move = p.z() != bub_pos().z();
    const bool going_up = p.z() > bub_pos().z();

    auto destination = p;

    // This is stair teleportation hackery.
    // TODO: Remove this in favor of stair alignment
    if( going_up ) {
        if( g->m.has_flag( TFLAG_GOES_UP, bub_pos() ) ) {
            destination = find_closest_stair( p, TFLAG_GOES_DOWN );
        }
    } else if( z_move ) {
        if( g->m.has_flag( TFLAG_GOES_DOWN, bub_pos() ) ) {
            destination = find_closest_stair( p, TFLAG_GOES_UP );
        }
    }

    // Allows climbing monsters to move on terrain with movecost <= 0
    Creature *critter = g->critter_at( destination, is_hallucination() );
    if( map_funcs::can_climb_over( g->m, destination ) ) {
        if( g->m.impassable( destination ) && critter == nullptr ) {
            if( flies() ) {
                moves -= 100;
                force = true;
                if( g->u.sees( *this ) ) {
                    add_msg( _( "The %1$s flies over the %2$s." ), name(),
                             g->m.has_flag_furn( "CLIMBABLE", p ) ? g->m.furnname( p ) :
                             g->m.tername( p ) );
                }
            } else if( climbs() ) {
                moves -= 150;
                force = true;
                if( g->u.sees( *this ) ) {
                    add_msg( _( "The %1$s climbs over the %2$s." ), name(),
                             g->m.has_flag_furn( "CLIMBABLE", p ) ? g->m.furnname( p ) :
                             g->m.tername( p ) );
                }
            }
        }
    }

    if( critter != nullptr ) {
        if( !step_on_critter ) {
            return false;
        }
        const auto attitude_to_critter = attitude_to( *critter );
        if( attitude_to_critter == Attitude::A_HOSTILE ||
            ( critter->is_monster() && has_flag( MF_ATTACKMON ) ) ) {
            return attack_at( destination );
        }
    }

    if( !can_squeeze_to( destination ) ) {
        return false;
    }

    // Make sure that we can move there, unless force is true.
    if( !force && !can_move_to( destination ) ) {
        return false;
    }

    if( !force ) {
        if( stagger_adjustment == 0.0f ) {
            return false;
        }
        // This adjustment is to make it so that monster movement speed relative to the player
        // is consistent even if the monster stumbles,
        // and the same regardless of the distance measurement mode.
        // Note: Keep this as float here or else it will cancel valid moves
        const float cost = static_cast<float>( climbs() &&
                                               g->m.has_flag( TFLAG_NO_FLOOR, p ) ? calc_climb_cost( bub_pos(),
                                                       destination ) : calc_movecost( bub_pos(),
                                                               destination ) );
        if( cost > 0.0f ) {
            moves -= static_cast<int>( std::ceil( cost ) );
        } else {
            return false;
        }
    }

    //Check for moving into/out of water
    bool was_water = g->m.is_divable( bub_pos() );
    bool will_be_water = on_ground && can_submerge() && g->m.is_divable( destination );

    // Attitude check is kinda slow, better gate it
    if( was_water != will_be_water && !flies() ) {
        if( attitude( &g->u ) != MATT_ATTACK ) {
            // Nothing, no need to spam
        } else if( was_water && !will_be_water && g->u.sees( p ) ) {
            // Use more dramatic messages for swimming monsters
            //~ Message when a monster emerges from water
            //~ %1$s: monster name, %2$s: leaps/emerges, %3$s: terrain name
            add_msg( m_warning, pgettext( "monster movement", "A %1$s %2$s from the %3$s!" ), name(),
                     swims() || has_flag( MF_AQUATIC ) ? _( "leaps" ) : _( "emerges" ),
                     g->m.tername( bub_pos() ) );
        } else if( !was_water && will_be_water && g->u.sees( destination ) ) {
            //~ Message when a monster enters water
            //~ %1$s: monster name, %2$s: dives/sinks, %3$s: terrain name
            add_msg( m_warning, pgettext( "monster movement", "A %1$s %2$s into the %3$s!" ), name(),
                     swims() || has_flag( MF_AQUATIC ) ? _( "dives" ) : _( "sinks" ),
                     g->m.tername( destination ) );
        }
    }

    setpos( destination );
    footsteps( destination );
    set_underwater( will_be_water );
    // If an aquatic monster is aggressive and on the surface, have it swim where the player can see it
    if( g->m.is_divable( destination ) && !g->m.has_flag( TFLAG_WATER_CUBE, destination ) &&
        anger > 10 && has_flag( MF_AQUATIC ) ) {
        set_underwater( false );
    }
    if( is_hallucination() ) {
        //Hallucinations don't do any of the stuff after this point
        return true;
    }

    if( type->size != creature_size::tiny && on_ground ) {
        const int sharp_damage = rng( 1, 10 );
        const int rough_damage = rng( 1, 2 );
        if( g->m.has_flag( "SHARP", bub_pos() ) && !one_in( 4 ) &&
            get_armor_cut( bodypart_id( "torso" ) ) < sharp_damage ) {
            apply_damage( nullptr, bodypart_id( "torso" ), sharp_damage );
        }
        if( g->m.has_flag( "ROUGH", bub_pos() ) && one_in( 6 ) &&
            get_armor_cut( bodypart_id( "torso" ) ) < rough_damage ) {
            apply_damage( nullptr, bodypart_id( "torso" ), rough_damage );
        }
    }

    if( g->m.has_flag( "UNSTABLE", destination ) && on_ground ) {
        add_effect( effect_bouldering, 1_turns );
    } else if( has_effect( effect_bouldering ) ) {
        remove_effect( effect_bouldering );
    }

    if( g->m.has_flag_ter_or_furn( TFLAG_NO_SIGHT, destination ) && on_ground ) {
        add_effect( effect_no_sight, 1_turns );
    } else if( has_effect( effect_no_sight ) ) {
        remove_effect( effect_no_sight );
    }

    g->m.creature_on_trap( *this );
    if( is_dead() ) {
        return true;
    }
    if( !will_be_water && ( digs() || can_dig() ) ) {
        set_underwater( g->m.ter( bub_pos() )->is_diggable() );
    }
    // Diggers turn the dirt into dirtmound
    if( digging() && g->m.ter( bub_pos() )->is_diggable() ) {
        int factor = 0;
        switch( type->size ) {
            case creature_size::tiny:
                factor = 100;
                break;
            case creature_size::small:
                factor = 30;
                break;
            case creature_size::medium:
                factor = 6;
                break;
            case creature_size::large:
                factor = 3;
                break;
            case creature_size::huge:
                factor = 1;
                break;
            default:
                factor = 6;
                break;
        }
        // TODO: make this take terrain type into account so diggers traveling under sand will create mounds of sand etc.
        if( one_in( factor ) ) {
            g->m.ter_set( bub_pos(), t_dirtmound );
        }
    }
    // Acid trail monsters leave... a trail of acid
    if( has_flag( MF_ACIDTRAIL ) ) {
        g->m.add_field( bub_pos(), fd_acid, 3 );
    }

    // Not all acid trail monsters leave as much acid. Every time this monster takes a step, there is a 1/5 chance it will drop a puddle.
    if( has_flag( MF_SHORTACIDTRAIL ) ) {
        if( one_in( 5 ) ) {
            g->m.add_field( bub_pos(), fd_acid, 3 );
        }
    }

    if( has_flag( MF_SLUDGETRAIL ) ) {
        for( const auto &sludge_p : g->m.points_in_radius( bub_pos(), 1 ) ) {
            const int fstr = 3 - ( std::abs( sludge_p.x() - bub_pos().x() ) + std::abs(
                                       sludge_p.y() - bub_pos().y() ) );
            if( fstr >= 2 ) {
                g->m.add_field( sludge_p, fd_sludge, fstr );
            }
        }
    }

    if( has_flag( MF_DRIPS_NAPALM ) ) {
        if( one_in( 10 ) ) {
            // if it has more napalm, drop some and reduce ammo in tank
            if( ammo[itype_pressurized_tank] > 0 ) {
                g->m.add_item_or_charges( bub_pos(), item::spawn( "napalm", calendar::turn, 50 ) );
                ammo[itype_pressurized_tank] -= 50;
            } else {
                // TODO: remove MF_DRIPS_NAPALM flag since no more napalm in tank
                // Not possible for now since flag check is done on type, not individual monster
            }
        }
    }
    if( has_flag( MF_DRIPS_GASOLINE ) ) {
        if( one_in( 5 ) ) {
            // TODO: use same idea that limits napalm dripping
            g->m.add_item_or_charges( bub_pos(), item::spawn( "gasoline" ) );
        }
    }
    return true;
}

bool monster::push_to( const tripoint_bub_ms &p, const int boost, const size_t depth )
{
    if( is_hallucination() ) {
        // Don't let hallucinations push, not even other hallucinations
        return false;
    }

    if( !has_flag( MF_PUSH_MON ) || depth > 2 || has_effect( effect_pushed ) ) {
        return false;
    }

    // TODO: Generalize this to Creature
    monster *const critter = g->critter_at<monster>( p );
    if( critter == nullptr || critter == this ||
        p == bub_pos() || critter->movement_impaired() ) {
        return false;
    }

    if( !can_move_to( p ) ) {
        return false;
    }

    if( critter->is_hallucination() ) {
        // Kill the hallu, but return false so that the regular move_to is uses instead
        critter->die( nullptr );
        return false;
    }

    // Stability roll of the pushed critter
    const int defend = critter->stability_roll();
    // Stability roll of the pushing zed
    const int attack = stability_roll() + boost;
    if( defend > attack ) {
        return false;
    }

    const int movecost_from = 50 * g->m.move_cost( p );
    const int movecost_attacker = std::max( movecost_from, 200 - 10 * ( attack - defend ) );
    const auto dir = p - bub_pos();

    // Mark self as pushed to simplify recursive pushing
    add_effect( effect_pushed, 1_turns );

    for( size_t i = 0; i < 6; i++ ) {
        const point d{ rng( -1, 1 ), rng( -1, 1 ) };
        if( d.x == 0 && d.y == 0 ) {
            continue;
        }

        // Pushing forward is easier than pushing aside
        const int direction_penalty = std::abs( d.x - dir.x() ) + std::abs( d.y - dir.y() );
        if( direction_penalty > 2 ) {
            continue;
        }

        tripoint_bub_ms dest( p + d );
        const int dest_movecost_from = 50 * g->m.move_cost( dest );

        // Pushing into cars/windows etc. is harder
        const int movecost_penalty = g->m.move_cost( dest ) - 2;
        if( movecost_penalty <= -2 || get_map().obstructed_by_vehicle_rotation( p, dest ) ) {
            // Can't push into unpassable terrain
            continue;
        }

        int roll = attack - ( defend + direction_penalty + movecost_penalty );
        if( roll < 0 ) {
            continue;
        }

        Creature *critter_recur = g->critter_at( dest );
        if( !( critter_recur == nullptr || critter_recur->is_hallucination() ) ) {
            // Try to push recursively
            monster *mon_recur = dynamic_cast< monster * >( critter_recur );
            if( mon_recur == nullptr ) {
                continue;
            }

            if( critter->push_to( dest, roll, depth + 1 ) ) {
                // The tile isn't necessarily free, need to check
                if( !g->critter_at( p ) ) {
                    move_to( p );
                }

                moves -= movecost_attacker;

                // Don't knock down a creature that successfully
                // pushed another creature, just reduce moves
                critter->moves -= dest_movecost_from;
                return true;
            } else {
                return false;
            }
        }

        critter_recur = g->critter_at( dest );
        if( critter_recur != nullptr ) {
            if( critter_recur->is_hallucination() ) {
                critter_recur->die( nullptr );
            }
        } else if( !critter->has_flag( MF_IMMOBILE ) ) {
            critter->setpos( dest );
            move_to( p );
            moves -= movecost_attacker;
            critter->add_effect( effect_downed, time_duration::from_turns( movecost_from / 100 + 1 ) );
        }
        return true;
    }

    // Try to trample over a much weaker zed (or one with worse rolls)
    // Don't allow trampling with boost
    if( boost > 0 || attack < 2 * defend ) {
        return false;
    }

    g->swap_critters( *critter, *this );
    critter->add_effect( effect_stunned, rng( 0_turns, 2_turns ) );
    // Only print the message when near player or it can get spammy
    if( rl_dist( g->u.bub_pos(), bub_pos() ) < 4 && g->u.sees( *critter ) ) {
        add_msg( m_warning, _( "%1$s tramples %2$s" ),
                 disp_name( false, true ), critter->disp_name() );
    }

    moves -= movecost_attacker;
    if( movecost_from > 100 ) {
        critter->add_effect( effect_downed, time_duration::from_turns( movecost_from / 100 + 1 ) );
    } else {
        critter->moves -= movecost_from;
    }

    return true;
}

/**
 * Stumble in a random direction, but with some caveats.
 */
void monster::stumble()
{
    // Only move every 10 turns.
    if( !one_in( 10 ) ) {
        return;
    }

    map &here = get_map();

    std::vector<tripoint_bub_ms> valid_stumbles;
    valid_stumbles.reserve( 11 );
    const bool avoid_water = has_flag( MF_NO_BREATHE ) && !swims() && !has_flag( MF_AQUATIC );
    for( const auto &dest : here.points_in_radius( bub_pos(), 1 ) ) {
        if( dest != bub_pos() ) {
            if( here.ramp_offset( bub_pos(), dest ) < 0 ) {
                valid_stumbles.emplace_back( dest.xy(), dest.z() - 1 );
            } else if( here.ramp_offset( bub_pos(), dest ) > 0 ) {
                valid_stumbles.emplace_back( dest.xy(), dest.z() + 1 );
            } else {
                valid_stumbles.push_back( dest );
            }
        }
    }
    tripoint_bub_ms below( bub_pos().x(), bub_pos().y(), bub_pos().z() - 1 );
    if( here.valid_move( bub_pos(), below, false, true ) ) {
        valid_stumbles.push_back( below );
    }
    while( !valid_stumbles.empty() && !is_dead() ) {
        const tripoint_bub_ms dest = random_entry_removed( valid_stumbles );
        if( can_move_to( dest ) &&
            //Stop zombies and other non-breathing monsters wandering INTO water
            //(Unless they can swim/are aquatic)
            //But let them wander OUT of water if they are there.
            !( avoid_water &&
               here.has_flag( TFLAG_SWIMMABLE, dest ) &&
               !here.has_flag( TFLAG_SWIMMABLE, bub_pos() ) ) &&
            ( g->critter_at( dest, is_hallucination() ) == nullptr ) ) {
            if( move_to( dest, true, false ) ) {
                break;
            }
        }
    }
}

void monster::knock_back_to( const tripoint_bub_ms &to )
{
    if( to == bub_pos() ) {
        return; // No effect
    }

    if( is_hallucination() ) {
        die( nullptr );
        return;
    }

    bool u_see = g->u.sees( to );

    // First, see if we hit another monster
    if( monster *const z = g->critter_at<monster>( to ) ) {
        apply_damage( z, bodypart_id( "torso" ), static_cast<float>( z->type->size ) );
        add_effect( effect_stunned, 1_turns );
        if( type->size > 1 + z->type->size ) {
            z->knock_back_from( bub_pos() ); // Chain reaction!
            z->apply_damage( this, bodypart_id( "torso" ), static_cast<float>( type->size ) );
            z->add_effect( effect_stunned, 1_turns );
        } else if( type->size > z->type->size ) {
            z->apply_damage( this, bodypart_id( "torso" ), static_cast<float>( type->size ) );
            z->add_effect( effect_stunned, 1_turns );
        }
        z->check_dead_state();

        if( u_see ) {
            add_msg( _( "The %1$s bounces off a %2$s!" ), name(), z->name() );
        }

        return;
    }

    if( npc *const p = g->critter_at<npc>( to ) ) {
        apply_damage( p, bodypart_id( "torso" ), 3 );
        add_effect( effect_stunned, 1_turns );
        p->deal_damage( this, bodypart_id( "torso" ), damage_instance( DT_BASH,
                        static_cast<float>( type->size ) ) );
        if( u_see ) {
            add_msg( _( "The %1$s bounces off %2$s!" ), name(), p->name );
        }

        p->check_dead_state();
        return;
    }

    // If we're still in the function at this point, we're actually moving a tile!
    // die_if_drowning will kill the monster if necessary, but if the deep water
    // tile is on a vehicle, we should check for swimmers out of water
    if( !die_if_drowning( to ) && has_flag( MF_AQUATIC ) ) {
        die( nullptr );
        if( u_see ) {
            add_msg( _( "The %s flops around and dies!" ), name() );
        }
    }

    if( g->m.impassable( to ) ) {

        // It's some kind of wall.
        apply_damage( nullptr, bodypart_id( "torso" ), static_cast<float>( type->size ) );
        add_effect( effect_stunned, 2_turns );
        if( u_see ) {
            add_msg( _( "The %1$s bounces off a %2$s." ), name(),
                     g->m.obstacle_name( to ) );
        }

    } else { // It's no wall
        setpos( to );

        map &here = get_map();
        here.creature_on_trap( *this );
    }
    check_dead_state();
}

/* will_reach() is used for determining whether we'll get to stairs (and
 * potentially other locations of interest).  It is generally permissive.
 * TODO: Pathfinding;
         Make sure that non-smashing monsters won't "teleport" through windows
         Injure monsters if they're gonna be walking through pits or whatever
 */
bool monster::will_reach( const point_bub_ms &p )
{
    monster_attitude att = attitude( &g->u );
    if( att != MATT_FOLLOW && att != MATT_ATTACK && att != MATT_FRIEND && att != MATT_ZLAVE ) {
        return false;
    }

    if( digs() || has_flag( MF_AQUATIC ) ) {
        return false;
    }

    if( ( has_flag( MF_IMMOBILE ) || has_flag( MF_STATIONARY ) || has_flag( MF_RIDEABLE_MECH ) ) &&
        ( bub_pos().xy() != p ) ) {
        return false;
    }

    auto path = g->m.route( bub_pos(), tripoint_bub_ms( p, bub_pos().z() ),
                            get_legacy_pathfinding_settings_avoiding_hazards() );
    if( path.empty() ) {
        return false;
    }

    if( has_flag( MF_SMELLS ) && g->scent.get( bub_pos() ) > 0 &&
        g->scent.get( { p, bub_pos().z() } ) > g->scent.get( bub_pos() ) ) {
        return true;
    }

    if( can_hear() && wandf > 0 && rl_dist( wander_pos.xy(), p ) <= 2 &&
        rl_dist( point_bub_ms( bub_pos().x(), bub_pos().y() ), wander_pos.xy() ) <= wandf ) {
        return true;
    }

    if( can_see() && sees( tripoint_bub_ms( p, bub_pos().z() ) ) ) {
        return true;
    }

    return false;
}

int monster::turns_to_reach( const point_bub_ms &p )
{
    // HACK: This function is a(n old) temporary hack that should soon be removed
    auto path = g->m.route( bub_pos(), tripoint_bub_ms( p, bub_pos().z() ),
                            get_legacy_pathfinding_settings_avoiding_hazards() );
    if( path.empty() ) {
        return 999;
    }

    double turns = 0.;
    for( size_t i = 0; i < path.size(); i++ ) {
        const tripoint_bub_ms &next = path[i];
        if( g->m.impassable( next ) ) {
            // No bashing through, it looks stupid when you go back and find
            // the doors intact.
            return 999;
        } else if( i == 0 ) {
            turns += static_cast<double>( calc_movecost( bub_pos(), next ) ) / get_speed();
        } else {
            turns += static_cast<double>( calc_movecost( path[i - 1], next ) ) / get_speed();
        }
    }

    return static_cast<int>( turns + .9 ); // Halve (to get turns) and round up
}

void monster::shove_vehicle( const tripoint_bub_ms &remote_destination,
                             const tripoint_bub_ms &nearby_destination )
{
    if( is_hallucination() ) {
        return;
    }
    if( this->has_flag( MF_PUSH_VEH ) ) {
        auto vp = g->m.veh_at( nearby_destination );
        if( vp ) {
            vehicle &veh = vp->vehicle();
            const units::mass veh_mass = veh.total_mass();
            int shove_moves_minimal = 0;
            int shove_veh_mass_moves_factor = 0;
            int shove_velocity = 0;
            float shove_damage_min = 0.00F;
            float shove_damage_max = 0.00F;
            switch( this->get_size() ) {
                case creature_size::tiny:
                case creature_size::small:
                    break;
                case creature_size::medium:
                    if( veh_mass < 500_kilogram ) {
                        shove_moves_minimal = 150;
                        shove_veh_mass_moves_factor = 20;
                        shove_velocity = 500;
                        shove_damage_min = 0.00F;
                        shove_damage_max = 0.01F;
                    }
                    break;
                case creature_size::large:
                    if( veh_mass < 1000_kilogram ) {
                        shove_moves_minimal = 100;
                        shove_veh_mass_moves_factor = 8;
                        shove_velocity = 447;
                        shove_damage_min = 0.00F;
                        shove_damage_max = 0.03F;
                    }
                    break;
                case creature_size::huge:
                    if( veh_mass < 2000_kilogram ) {
                        shove_moves_minimal = 50;
                        shove_veh_mass_moves_factor = 4;
                        shove_velocity = 671;
                        shove_damage_min = 0.00F;
                        shove_damage_max = 0.05F;
                    }
                    break;
                default:
                    break;
            }
            if( shove_velocity > 0 ) {
                if( g->u.sees( bub_pos() ) ) {
                    //~ %1$s - monster name, %2$s - vehicle name
                    g->u.add_msg_if_player( m_bad, _( "%1$s shoves %2$s out of their way!" ),
                                            disp_name( false, true ), veh.disp_name() );
                }
                int shove_moves = shove_veh_mass_moves_factor * veh_mass / 10_kilogram;
                shove_moves = std::max( shove_moves, shove_moves_minimal );
                this->mod_moves( -shove_moves );
                const auto destination_delta( remote_destination - nearby_destination );
                const auto shove_delta = tripoint_rel_ms( clamp( destination_delta.x(), -1, 1 ),
                                         clamp( destination_delta.y(), -1, 1 ),
                                         clamp( destination_delta.z(), -1, 1 ) );
                veh.skidding = true;
                veh.velocity = shove_velocity;
                if( shove_delta != tripoint_rel_ms::zero() ) {
                    if( shove_delta.z() != 0 ) {
                        veh.vertical_velocity = shove_delta.z() < 0 ? -shove_velocity : +shove_velocity;
                    }
                    g->m.move_vehicle( veh, shove_delta, veh.face );
                }
                veh.move = tileray( shove_delta.xy() );
                veh.smash( g->m, shove_damage_min, shove_damage_max, 0.10F );
            }
        }
    }
}
