#include "player_activity.h"

#include "action_time_scale.h"
#include "activity_actor.h"
#include "activity_actor_definitions.h"
#include "activity_handlers.h"
#include "activity_type.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catalua.h"
#include "character.h"
#include "character_turn.h"
#include "color.h"
#include "construction_partial.h"
#include "crafting.h"
#include "craft/crafting_quality.h"
#include "distraction_manager.h"
#include "flag.h"
#include "game.h"
#include "item.h"
#include "itype.h"
#include "map/map.h"
#include "memory_fast.h"
#include "npc.h"
#include "options.h"
#include "player.h"
#include "player_activity_ptr.h"
#include "profile.h"
#include "recipe.h"
#include "rng.h"
#include "skill.h"
#include "sounds.h"
#include "utils/string_formatter.h"
#include "utils/string_id.h"
#include "translations.h"
#include "type_id.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

using metric = std::pair<units::mass, units::volume>;

static const activity_id ACT_ADV_INVENTORY( "ACT_ADV_INVENTORY" );
static const activity_id ACT_AIM( "ACT_AIM" );
static const activity_id ACT_ARMOR_LAYERS( "ACT_ARMOR_LAYERS" );
static const activity_id ACT_ASSIST( "ACT_ASSIST" );
static const activity_id ACT_ATM( "ACT_ATM" );
static const activity_id ACT_BURROW( "ACT_BURROW" );
static const activity_id ACT_CHOP_LOGS( "ACT_CHOP_LOGS" );
static const activity_id ACT_CHOP_PLANKS( "ACT_CHOP_PLANKS" );
static const activity_id ACT_CHOP_TREE( "ACT_CHOP_TREE" );
static const activity_id ACT_CLEAR_RUBBLE( "ACT_CLEAR_RUBBLE" );
static const activity_id ACT_CONSUME_DRINK_MENU( "ACT_CONSUME_DRINK_MENU" );
static const activity_id ACT_CONSUME_FOOD_MENU( "ACT_CONSUME_FOOD_MENU" );
static const activity_id ACT_CONSUME_MEDS_MENU( "ACT_CONSUME_MEDS_MENU" );
static const activity_id ACT_CRAFT( "ACT_CRAFT" );
static const activity_id ACT_TOGGLE_GATE( "ACT_TOGGLE_GATE" );
static const activity_id ACT_AUTODRIVE( "ACT_AUTODRIVE" );
static const activity_id ACT_GUNMOD_ADD( "ACT_GUNMOD_ADD" );
static const activity_id ACT_RELOAD( "ACT_RELOAD" );
static constexpr auto craft_bench_type_idx = 1;
static constexpr auto craft_tools_mult_percent_idx = 2;
static const activity_id ACT_DIG( "ACT_DIG" );
static const activity_id ACT_DIG_CHANNEL( "ACT_DIG_CHANNEL" );
static const activity_id ACT_EAT_MENU( "ACT_EAT_MENU" );
static const activity_id ACT_FILL_PIT( "ACT_FILL_PIT" );
static const activity_id ACT_HACKSAW( "ACT_HACKSAW" );
static const activity_id ACT_JACKHAMMER( "ACT_JACKHAMMER" );
static const activity_id ACT_PICKAXE( "ACT_PICKAXE" );
static const activity_id ACT_READ( "ACT_READ" );
static const activity_id ACT_TRAVELLING( "ACT_TRAVELLING" );
static const activity_id ACT_VEHICLE( "ACT_VEHICLE" );
static const activity_id ACT_TRY_SLEEP( "ACT_TRY_SLEEP" );
static const activity_id ACT_WAIT( "ACT_WAIT" );
static const activity_id ACT_WAIT_NPC( "ACT_WAIT_NPC" );
static const activity_id ACT_WAIT_STAMINA( "ACT_WAIT_STAMINA" );
static const activity_id ACT_WAIT_WEATHER( "ACT_WAIT_WEATHER" );

auto activity_uses_calendar_duration_progress( const activity_id &id ) -> bool
{
    return id == ACT_TRY_SLEEP || id == ACT_WAIT || id == ACT_WAIT_NPC ||
           id == ACT_WAIT_STAMINA || id == ACT_WAIT_WEATHER;
}

static auto progress_per_calendar_turn_for( const player_activity &activity ) -> int
{
    return activity_uses_calendar_duration_progress( activity.id() ) ?
           action_time_scale::base_moves_per_turn :
           activity.speed.calendar_moves_per_turn();
}

static auto progress_per_tick_for( const player_activity &activity ) -> int
{
    return activity_uses_calendar_duration_progress( activity.id() ) ?
           action_time_scale::calendar_progress_per_tick() :
           action_time_scale::activity_progress_per_tick();
}

player_activity::player_activity() : type( activity_id::NULL_ID() ) { }

player_activity::player_activity( activity_id t, int turns, int Index, int pos,
                                  const std::string &name_in ) :
    type( t ), moves_total( turns ), moves_left( turns ),
    index( Index ),
    position( pos ), name( name_in ),
    placement( tripoint_min ), auto_resume( false )
{
}

player_activity::player_activity( std::unique_ptr<activity_actor> &&actor_ ) : type(
        actor_->get_type() ),
    actor( std::move( actor_ ) ), moves_total( 0 ), moves_left( 0 )
{
}

player_activity::~player_activity() = default;


void player_activity::resolve_active()
{
    if( active ) {
        active = false;
    } else {
        delete this;
    }
}

void player_activity::set_to_null()
{
    type = activity_id::NULL_ID();
    sfx::end_activity_sounds(); // kill activity sounds when activity is nullified
}


int player_activity::get_value( size_t index, int def ) const
{
    return index < values.size() ? values[index] : def;
}

std::string player_activity::get_str_value( size_t index, const std::string &def ) const
{
    return index < str_values.size() ? str_values[index] : def;
}

void player_activity::init_all_moves( Character &who )
{
    speed = activity_speed();
    speed.type = type;
    if( type->assistable() ) {
        get_assistants( who );
        speed.assistant_count = assistants().size();
    }
    if( type->bench_affected() ) {
        speed.find_best_bench( who.bub_pos() );
    }
    if( actor ) {
        speed.morale_factor_custom_formula = [&]( const Character & who ) {
            return actor->calc_morale_factor( who );
        };
        speed.tools_factor_custom_formula = [&]( const q_reqs & reqs,
        const inventory & inv ) {
            return actor->calc_tools_factor( reqs, inv );
        };
        speed.stats_factor_custom_formula = [&]( const Character & who,
        const stat_reqs & reqs ) {
            return actor->calc_stats_factors( who, reqs );
        };
        speed.skills_factor_custom_formula = [&]( const Character & who,
        const skill_reqs & reqs ) {
            return actor->calc_skill_factor( who, reqs );
        };

        actor->calc_all_moves( *this, who );
    } else {
        speed.calc_all_moves( who );
    }
}

std::vector<weak_ptr_fast<npc>> &player_activity::assistants()
{
    if( !assistants_ids_.empty() && assistants_.empty() ) {
        for( weak_ptr_fast<npc> npc_ : * ( g->all_npcs().items ) ) {
            if( auto npc_ptr = npc_.lock() ) {
                if( assistants_ids_.contains( npc_ptr->getID().get_value() ) ) {
                    assistants_.push_back( npc_ );
                }
            }
        }
    }
    return assistants_;
}

std::vector<weak_ptr_fast<npc>> player_activity::get_assistants( const Character &who,
                             unsigned short max )
{
    if( max < 1 ) {
        return {};
    }
    int n = 0;
    return g->get_npcs_pointers_if( [&]( const npc & npc_ ) {
        if( n >= max ) {
            return false;
        }
        // NPCs can help craft if awake, taking orders, within pickup range and have clear path
        bool ok = npc_.is_npc() && &npc_ != &who && !npc_.in_sleep_state() && npc_.is_obeying( who ) &&
                  npc_.activity->id() != ACT_ASSIST &&
                  rl_dist( npc_.bub_pos(), who.bub_pos() ) < PICKUP_RANGE &&
                  get_map().clear_path( who.bub_pos(), npc_.bub_pos(), PICKUP_RANGE, 1, 100 ) &&
                  !npc_.is_hallucination();
        if( ok ) {
            n++;
        }
        return ok;
    } );
}

void player_activity::get_assistants( const Character &who )
{
    unsigned short max = type->max_assistants();
    if( max < 1 ) {
        assistants_ = {};
        return;
    }

    assistants_ = get_assistants( who, max );
    for( weak_ptr_fast<npc> npc_ : assistants_ ) {
        if( auto npc_ptr = npc_.lock() ) {
            npc_ptr->assign_activity( std::make_unique<player_activity>
                                      ( std::make_unique<assist_activity_actor>() ) );
            assistants_ids_.insert( npc_ptr->getID().get_value() );
        }
    }
}

static std::string craft_progress_message( const avatar &u, const player_activity &act )
{
    const item *craft = &*act.targets.front();
    if( craft == nullptr ) {
        // Should never happen (?)
        return string_format( _( "%s…" ), act.get_verb().translated() );
    }

    // Horrid copypaste warning! TODO: Functions
    const recipe &rec = craft->get_making();
    const auto bench_pos = act.coords.front();
    // Ugly
    const auto bench_t = bench_type( act.values[craft_bench_type_idx] );

    const bench_location bench{ bench_t, bench_pos };

    const float light_mult = lighting_crafting_speed_multiplier( u, rec );
    const float bench_mult = workbench_crafting_speed_multiplier( *craft, bench );
    const float morale_mult = morale_crafting_speed_multiplier( u, rec );
    const auto tools_mult = ( act.values.size() > craft_tools_mult_percent_idx )
                            ? static_cast<float>( act.values[craft_tools_mult_percent_idx] ) / 100.0f
                            : crafting_tools_speed_multiplier( u, rec );
    const int assistants = u.available_assistant_count( craft->get_making() );
    const float base_total_moves = std::max( 1, rec.batch_time( craft->charges, 1.0f, 0 ) );
    const float assist_total_moves = std::max( 1, rec.batch_time( craft->charges, 1.0f, assistants ) );
    const float assist_mult = base_total_moves / assist_total_moves;
    const float speed_mult = u.get_speed() / 100.0f;
    const float mutation_mult = u.mutation_value( "crafting_speed_modifier" );
    const float game_opt_mult = get_option<int>( "CRAFTING_SPEED_MULT" ) == 0
                                ? 9999
                                : 100.0f / get_option<int>( "CRAFTING_SPEED_MULT" );

    auto total_mult_without_enchant = bench_mult * assist_mult * tools_mult * light_mult * morale_mult *
                                      mutation_mult * game_opt_mult;

    const auto enchant_mult_add = u.bonus_from_enchantments( total_mult_without_enchant,
                                  enchantment_value_id( "CRAFTING_SPEED" ) );

    const float total_mult = total_mult_without_enchant + enchant_mult_add;

    const auto enchant_mult = total_mult / total_mult_without_enchant;

    const double remaining_percentage = 1.0 - craft->get_counter() / 10'000'000.0;
    int remaining_turns = remaining_percentage * base_total_moves / 100 / std::max( 0.01f, total_mult );
    std::string time_desc = string_format( _( "Time left: %s" ),
                                           to_string( time_duration::from_turns( remaining_turns ) ) );

    const std::array<std::pair<float, std::string>, 9> mults_with_data = { {
            { total_mult, _( "Total" ) },
            { speed_mult, _( "Speed" ) },
            { light_mult, _( "Light" ) },
            { bench_mult, _( "Workbench" ) },
            { morale_mult, _( "Morale" ) },
            { tools_mult, _( "Tools" ) },
            { assist_mult, _( "Assistants" ) },
            { mutation_mult, _( "Traits" ) },
            { enchant_mult, _( "Misc" ) }
        }
    };
    std::string mults_desc = _( "Crafting speed multipliers:\n" );
    // Hack to make sure total always shows
    bool first = true;
    for( const std::pair<float, std::string> &p : mults_with_data ) {
        int percent = static_cast<int>( p.first * 100 );
        if( first || percent != 100 ) {
            nc_color col = percent > 100 ? c_green : c_red;
            std::string colorized = colorize( std::to_string( percent ) + '%', col );
            mults_desc += string_format( _( "%s: %s\n" ), p.second, colorized );
        }
        first = false;
    }

    return string_format( _( "%s: %s\n\n%s\n\n%s" ), act.get_verb().translated(), craft->tname(),
                          time_desc,
                          mults_desc );
}

static std::string format_spd( float level, std::string name, int indent = 0,
                               bool force_show = false )
{
    if( !force_show && level == 1.0f ) {
        return "";
    }
    int percent = static_cast<int>( std::roundf( level * 100.0f ) );
    nc_color col = percent == 100
                   ? c_white
                   : percent > 100 ? c_green : c_red;
    std::string spaces = "";
    std::string colorized = colorize( std::to_string( percent ) + '%', col );
    return string_format( _( " %s- %s: %s\n" ), spaces.insert( 0, indent, ' ' ), name, colorized );
}

auto player_activity::progress_percent() const -> std::optional<int> // *NOPAD*
{
    if( type == ACT_CRAFT ) {
        // Crafts driven by craft_activity_actor (NPCs included) track progress in the actor.
        if( const auto *craft = dynamic_cast<const craft_activity_actor *>( actor.get() ) ) {
            return std::clamp( craft->get_craft_counter() / 100'000, 0, 100 );
        }
        if( targets.empty() || !targets.front() ) {
            return std::nullopt;
        }
        return std::clamp( targets.front()->get_counter() / 100'000, 0, 100 );
    }
    if( actor ) {
        if( actor->progress.empty() || actor->progress.get_moves_total() <= 0 ) {
            return std::nullopt;
        }
        return std::clamp( 100 - actor->progress.get_moves_left() * 100 /
                           actor->progress.get_moves_total(), 0, 100 );
    }
    if( moves_total > 0 ) {
        return std::clamp( 100 - moves_left * 100 / moves_total, 0, 100 );
    }
    return std::nullopt;
}

auto player_activity::target_name() const -> std::optional<std::string> // *NOPAD*
{
    if( type == ACT_CRAFT ) {
        if( const auto *craft = dynamic_cast<const craft_activity_actor *>( actor.get() ) ) {
            if( craft->get_recipe() != nullptr ) {
                return craft->get_recipe()->result_name();
            }
        }
        if( !targets.empty() && targets.front() && targets.front()->is_craft() ) {
            return targets.front()->get_making().result_name();
        }
        return std::nullopt;
    }
    // These two record placeholder names in their progress queue.
    if( type == ACT_AUTODRIVE || type == ACT_TOGGLE_GATE ) {
        return std::nullopt;
    }
    // Actor-based activities (construction, digging, salvage, ...) name their current task.
    if( actor && !actor->progress.empty() && !actor->progress.front().target_name.empty() ) {
        return actor->progress.front().target_name;
    }
    // Legacy activities whose first target is the item being worked on.
    if( type == ACT_READ || type == ACT_RELOAD || type == ACT_GUNMOD_ADD ) {
        if( !targets.empty() && targets.front() ) {
            return targets.front()->tname( 1, false );
        }
    }
    return std::nullopt;
}

std::optional<std::string> player_activity::get_progress_message( const avatar &u ) const
{
    if( !type || get_verb().empty() ) {
        return std::optional<std::string>();
    }
    if( !type->special() && type->verbose_tooltip() ) {

        /*
        * Progress block
        */
        std::string target = "";
        std::string progress_desc = "Progress: ";
        const auto progress_per_calendar_turn = progress_per_calendar_turn_for( *this );

        /*
         * TODO progress for targets
         * proper use of activity_actor::targets for all activities
         * must be implementated for proper work of multiple targets
         */
        if( actor ) {
            if( actor->progress.empty() ) {
                target = string_format( ": %s", actor->progress.front().target_name );
                progress_desc = "";
                //shouldn't ever happend actually
                debugmsg( "Progress counter is empty, despite activity using actor, total tasks %s",
                          actor->progress.get_total_tasks() );
            } else {
                target = string_format( ": %s", actor->progress.front().target_name );
                if( actor->progress.get_total_tasks() > 1 ) {
                    progress_desc += "\n - Total: ";
                    progress_desc += string_format( "%.1f%%\n",
                                                    ( 1.0f - float( actor->progress.get_moves_left() ) / actor->progress.get_moves_total() ) * 100.0f );
                    progress_desc += string_format( _( "  - Processing %s out of %s\n" ), actor->progress.get_index(),
                                                    actor->progress.get_total_tasks() );
                    progress_desc += string_format( _( "  - Estimated time: %s\n" ),
                                                    to_string( time_duration::from_turns(
                                                            action_time_scale::turns_for_progress( actor->progress.get_moves_left(),
                                                                    progress_per_calendar_turn ) ) ) );
                    progress_desc += " - Current: ";
                }
                progress_desc += string_format( "%.1f%%\n",
                                                ( 1.0f - float( actor->progress.front().moves_left ) / actor->progress.front().moves_total ) *
                                                100.0f );
                if( actor->progress.get_total_tasks() > 1 ) {
                    progress_desc += "  - ";
                }
                progress_desc += string_format( _( "Time left: %s\n" ),
                                                to_string( time_duration::from_turns(
                                                        action_time_scale::turns_for_progress( actor->progress.front().moves_left,
                                                                progress_per_calendar_turn ) ) ) );
            }
        } else {
            if( !targets.empty() && targets.front().is_accessible() && !targets.front().is_destroyed() ) {
                target = string_format( ": %s", targets.front()->tname( targets.front()->count() ) );
            }
            if( moves_total > 0 ) {
                progress_desc += string_format( "%.1f%%\n",
                                                ( 1.0f - float( moves_left ) / moves_total ) * 100.0f );
            }
            if( moves_left > 0 ) {
                progress_desc += string_format( _( "Time left: %s\n" ),
                                                to_string( time_duration::from_turns(
                                                        action_time_scale::turns_for_progress( moves_left,
                                                                progress_per_calendar_turn ) ) ) );
            }
            if( moves_total <= 0 && moves_left <= 0 ) {
                progress_desc = "";
            }
        }

        /*
        * Speed block
        */
        std::string mults_desc = string_format( _( "Speed multipliers:\n" ) );
        mults_desc += format_spd( speed.total(), "Total", 0, true );
        mults_desc += format_spd( speed.assist, "Assistants", 1 );
        mults_desc += format_spd( speed.light, "Light", 1 );
        mults_desc += format_spd( speed.morale, "Morale", 1 );
        mults_desc += format_spd( speed.player_speed, "Speed", 1 );
        mults_desc += format_spd( speed.skills, "Skills", 1 );
        mults_desc += format_spd( speed.tools, "Tools", 1 );
        mults_desc += format_spd( speed.bench_factor, "Workbench", 1 );
        mults_desc += format_spd( speed.stats_total(), "Stats", 1 );

        for( auto &stat : speed.stats ) {
            mults_desc += format_spd( stat.second, get_stat_name( stat.first ), 2 );
        }



        return string_format( _( "%s%s\n%s\n%s" ), get_verb().translated(),
                              target,
                              progress_desc,
                              mults_desc );
    }

    if( actor ) {
        act_progress_message msg = actor->get_progress_message( *this, u );
        if( msg.implemented ) {
            if( msg.msg_full ) {
                return *msg.msg_full;
            } else if( msg.msg_extra_info ) {
                return string_format( _( "%s: %s" ), get_verb().translated(), *msg.msg_extra_info );
            } else {
                return std::nullopt;
            }
        }
    }

    if( type == ACT_ADV_INVENTORY ||
        type == ACT_AIM ||
        type == ACT_ARMOR_LAYERS ||
        type == ACT_ATM ||
        type == ACT_CONSUME_DRINK_MENU ||
        type == ACT_CONSUME_FOOD_MENU ||
        type == ACT_CONSUME_MEDS_MENU ||
        type == ACT_EAT_MENU ) {
        return std::nullopt;
    }

    std::string extra_info;
    if( type == ACT_CRAFT ) {
        return craft_progress_message( u, *this );
    } else if( type == ACT_READ ) {
        if( const item *book = &*targets.front() ) {
            if( const auto &reading = book->type->book ) {
                const skill_id &skill = reading->skill;
                if( skill && u.get_skill_level( skill ) < reading->level &&
                    u.get_skill_level_object( skill ).can_train() ) {
                    const SkillLevel &skill_level = u.get_skill_level_object( skill );
                    //~ skill_name current_skill_level -> next_skill_level (% to next level)
                    extra_info = string_format( pgettext( "reading progress", "%s %d -> %d (%d%%)" ),
                                                skill->name(),
                                                skill_level.level(),
                                                skill_level.level() + 1,
                                                skill_level.exercise() );
                }
            }
        }
    } else if( moves_total > 0 ) {
        if( type == ACT_BURROW ||
            type == ACT_HACKSAW ||
            type == ACT_JACKHAMMER ||
            type == ACT_PICKAXE ||
            type == ACT_VEHICLE ||
            type == ACT_FILL_PIT ||
            type == ACT_DIG ||
            type == ACT_DIG_CHANNEL ||
            type == ACT_CHOP_TREE ||
            type == ACT_CHOP_LOGS ||
            type == ACT_CHOP_PLANKS
          ) {
            const int percentage = ( ( moves_total - moves_left ) * 100 ) / moves_total;

            extra_info = string_format( "%d%%", percentage );
        }
    }

    return extra_info.empty()
           ? string_format( _( "%s…" ), get_verb().translated() )
           : string_format( _( "%s: %s" ), get_verb().translated(), extra_info );
}

void player_activity::start_or_resume( Character &who, bool resuming )
{
    if( actor && !resuming ) {
        actor->start( *this, who );
    }
    init_all_moves( who );
    if( rooted() ) {
        who.rooted_message();
    }
}

void player_activity::do_turn( player &p )
{
    ZoneScopedN( "player_activity::do_turn" );
    active = true;
    on_out_of_scope _resolve_on_return( [this]() {
        this->resolve_active();
    } );

    /*
    * Auto-needs block
    * Should happen before activity or it may fail du to 0 moves
    */
    if( *this && type->will_refuel_fires() ) {
        try_fuel_fire( *this, p );
    }
    if( action_time_scale::once_every_this_tick( 30_minutes ) ) {
        no_food_nearby_for_auto_consume = false;
        no_drink_nearby_for_auto_consume = false;
    }
    if( *this && !p.is_npc() && type->valid_auto_needs() && !no_food_nearby_for_auto_consume ) {
        if( p.get_kcal_percent() < 0.95f ) {
            if( !find_auto_consume( p, consume_type::FOOD ) ) {
                no_food_nearby_for_auto_consume = true;
            }
        }
        if( p.get_thirst() > thirst_levels::thirsty && !no_drink_nearby_for_auto_consume ) {
            if( !find_auto_consume( p, consume_type::DRINK ) ) {
                no_drink_nearby_for_auto_consume = true;
            }
        }
    }

    if( p.is_npc() ) {
        if( p.restore_outbounds_activity() ) {
            // npc might be operating at the edge of the reality bubble.
            // or just now reloaded back into it, and their activity target might
            // be still unloaded, can cause infinite loops.
            set_to_null();
            p.drop_invalid_inventory();
            return;
        }
        if( p.activity->id() == ACT_ASSIST ) {
            p.moves = 0;
            return;
        }
    }

    /*
     * Moves block
     * This might finish the activity (set it to null)
    * Leave as is till full migration to actors for "NEITHER"
    */
    if( !type->special() ) {
        const auto consume_activity_progress = [&]( const int moves_total,
        const bool complex_partial_cost ) {
            if( actor ) {
                if( actor->progress.get_moves_left() >= moves_total ) {
                    actor->progress.mod_moves_left( -moves_total );
                    p.moves = 0;
                } else {
                    const auto progress_cost = complex_partial_cost ?
                                               moves_total - actor->progress.get_moves_left() :
                                               actor->progress.get_moves_left();
                    p.moves -= std::round( progress_cost * 100.0f / moves_total );
                    actor->progress.mod_moves_left( -actor->progress.get_moves_left() );
                }
            } else {
                if( moves_left >= moves_total ) {
                    moves_left -= moves_total;
                    p.moves = 0;
                } else {
                    const auto progress_cost = complex_partial_cost ?
                                               moves_total - moves_left :
                                               moves_left;
                    p.moves -= std::round( progress_cost * 100.0f / moves_total );
                    moves_left = 0;
                }
            }
        };

        if( activity_uses_calendar_duration_progress( id() ) ) {
            consume_activity_progress( progress_per_tick_for( *this ), false );
        } else if( type->complex_moves() ) {
            if( action_time_scale::once_every_this_tick( 1_minutes ) ) {
                calc_moves( p );
            }

            consume_activity_progress( speed.moves_per_turn(), true );
        } else {
            consume_activity_progress( progress_per_tick_for( *this ), false );
        }
    }

    if( actor ) {
        actor->do_turn( *this, p );
    } else {
        // Use the legacy turn function
        type->call_do_turn( this, &p );
    }

    if( *this ) {
        const auto callback_id = cata::get_lua_activity_on_turn( *this );
        if( !callback_id.empty() ) {
            cata::run_lua_activity_callback( callback_id, p, *this );
        }
    }

    /*
    * Stamina block
    */
    // Activities should never excessively drain stamina.
    // adjusted stamina because
    // autotravel doesn't reduce stamina after do_turn()
    // it just sets a destination, clears the activity, then moves afterwards
    // so set stamina -1 if that is the case
    // to simulate that the next step will surely use up some stamina anyway
    // this is to ensure that resting will occur when traveling overburdened

    int previous_stamina = p.get_stamina();
    const bool travel_activity = id() == ACT_TRAVELLING;
    const int adjusted_stamina = travel_activity ? p.get_stamina() - 1 : p.get_stamina();
    if( adjusted_stamina < previous_stamina && p.get_stamina() < p.get_stamina_max() / 3 ) {
        if( one_in( 50 ) ) {
            p.add_msg_if_player( _( "You pause for a moment to catch your breath." ) );
        }
        auto_resume = true;
        std::unique_ptr<player_activity> new_act = std::make_unique<player_activity>
                ( ACT_WAIT_STAMINA, to_moves<int>( 1_minutes ) );
        new_act->values.push_back( 200 + p.get_stamina_max() / 3 );
        p.assign_activity( std::move( new_act ) );
        return;
    }

    if( *this && type->rooted() ) {
        p.rooted();
        character_funcs::do_pause( p );
    }

    if( *this && complete() ) {
        // Note: For some activities "finish" is a misnomer; that's why we explicitly check if the
        // type is ACT_NULL below.
        if( actor ) {
            actor->finish( *this, p );
        } else {
            const auto callback_id = cata::get_lua_activity_on_finish( *this );
            if( !callback_id.empty() ) {
                cata::run_lua_activity_callback( callback_id, p, *this );
                set_to_null();
            } else if( !type->call_finish( this, &p ) ) {
                // "Finish" is never a misnomer for any activity without a finish function
                set_to_null();
            }
        }
        for( weak_ptr_fast<npc> npc : assistants() ) {
            if( auto true_npc = npc.lock() ) {
                true_npc->cancel_activity();
            }
        }

    }
    if( !p.activity ) {
        // Make sure data of previous activity is cleared
        p.activity = std::make_unique<player_activity>();
        p.resume_backlog_activity();

        // If whatever activity we were doing forced us to pick something up to
        // handle it, drop any overflow that may have caused
        p.drop_invalid_inventory();
    }
}

void player_activity::canceled( Character &who )
{
    if( *this && actor ) {
        actor->canceled( *this, who );
    }
    for( weak_ptr_fast<npc> npc : assistants() ) {
        if( auto true_npc = npc.lock() ) {
            true_npc->cancel_activity();
        }
    }
}

template <typename T>
bool containers_equal( const T &left, const T &right )
{
    if( left.size() != right.size() ) {
        return false;
    }

    return std::equal( left.begin(), left.end(), right.begin() );
}

bool player_activity::can_resume_with( const player_activity &other, const Character &who ) const
{
    // Should be used for relative positions
    // And to forbid resuming now-invalid crafting

    if( !*this || !other || type->no_resume() ) {
        return false;
    }

    if( id() != other.id() ) {
        return false;
    }

    // if actor XOR other.actor then id() != other.id() so
    // we will correctly return false based on final return statement
    if( actor && other.actor ) {
        return actor->can_resume_with( *other.actor, who );
    }

    if( id() == ACT_CLEAR_RUBBLE ) {
        if( other.coords.empty() || other.coords[0] != coords[0] ) {
            return false;
        }
    } else if( id() == ACT_READ ) {
        // Return false if any NPCs joined or left the study session
        // the vector {1, 2} != {2, 1}, so we'll have to check manually
        if( values.size() != other.values.size() ) {
            return false;
        }
        for( int foo : other.values ) {
            if( !std::ranges::contains( values, foo ) ) {
                return false;
            }
        }
        if( targets.empty() || other.targets.empty() || targets[0] != other.targets[0] ) {
            return false;
        }
    } else if( id() == ACT_VEHICLE ) {
        if( values != other.values || str_values != other.str_values ) {
            return false;
        }
    }

    return !auto_resume && index == other.index &&
           position == other.position && name == other.name && targets == other.targets;
}

bool player_activity::is_distraction_ignored( distraction_type type ) const
{
    return ( get_distraction_manager().is_ignored( type ) ||
             ignored_distractions.contains( type ) );
}

void player_activity::ignore_distraction( distraction_type type )
{
    ignored_distractions.emplace( type );
}

void player_activity::allow_distractions()
{
    ignored_distractions.clear();
}

void player_activity::inherit_distractions( const player_activity &other )
{
    for( auto &type : other.ignored_distractions ) {
        ignore_distraction( type );
    }
}


activity_ptr::activity_ptr() : act( std::make_unique<player_activity>() ) {}

activity_ptr::activity_ptr( activity_ptr && )  noexcept = default;
activity_ptr::activity_ptr( std::unique_ptr<player_activity> &&source )
{
    check_active();
    act = std::move( source );
}
activity_ptr &activity_ptr::operator=( activity_ptr &&source ) noexcept
{
    if( this != &source ) {
        check_active();
        act = std::move( source.act );
    }
    return *this;
}
activity_ptr &activity_ptr::operator=( std::unique_ptr<player_activity> &&source )
{
    check_active();
    act = std::move( source );
    return *this;
}

activity_ptr::~activity_ptr()
{
    check_active();
};

void activity_ptr::check_active()
{
    if( act && act->active ) {
        //If the activity is active then we're currently inside it's do_turn so it's not safe to delete it.
        //It will delete itself at the end of it's do_turn function.
        act->active = false;
        player_activity *ptr = act.release();
        ( void )ptr;
    }
}

std::unique_ptr<player_activity> activity_ptr::release()
{
    std::unique_ptr<player_activity> ret = std::move( act );
    act = std::make_unique < player_activity>();
    return ret;
}

activity_ptr::operator bool() const
{
    return !!*act;
}

void activity_ptr::serialize( JsonOut &json ) const
{
    act->serialize( json );
}

void activity_ptr::deserialize( JsonIn &jsin )
{
    act->deserialize( jsin );
}

auto player_activity::add_tool( item *it ) -> void
{
    if( it && !it->has_flag( flag_PSEUDO ) ) {
        tools_.emplace_back( it );
    }
}
