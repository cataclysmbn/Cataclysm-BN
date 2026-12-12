#include "creature_tracker.h"

#include "debug.h"
#include "explosion_queue.h"
#include "map/map.h"
#include "mongroup.h"
#include "monster.h"
#include "mtype.h"
#include "math/point.h"
#include "utils/string_formatter.h"
#include "type_id.h"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <ostream>
#include <ranges>
#include <string>
#include <utility>

#define dbg(x) DebugLogFL((x),DC::Game)

Creature_tracker::Creature_tracker() = default;

Creature_tracker::~Creature_tracker() = default;

auto Creature_tracker::find( const tripoint_bub_ms &pos ) const -> shared_ptr_fast<monster>
{
    return find( bub_to_abs( pos ) );
}

auto Creature_tracker::find( const tripoint_abs_ms &pos ) const -> shared_ptr_fast<monster>
{
    const auto iter = monsters_by_location.find( pos );
    if( iter != monsters_by_location.end() ) {
        const auto &mon_ptr = iter->second;
        if( !mon_ptr->is_dead() ) {
            return mon_ptr;
        }
    }
    return nullptr;
}

int Creature_tracker::temporary_id( const monster &critter ) const
{
    const auto iter = std::ranges::find_if( monsters_list,
    [&]( const shared_ptr_fast<monster> &ptr ) {
        return ptr.get() == &critter;
    } );
    if( iter == monsters_list.end() ) {
        return -1;
    }
    return iter - monsters_list.begin();
}

shared_ptr_fast<monster> Creature_tracker::from_temporary_id( const int id )
{
    if( static_cast<size_t>( id ) < monsters_list.size() ) {
        return monsters_list[id];
    } else {
        return nullptr;
    }
}

bool Creature_tracker::add( const shared_ptr_fast<monster> &critter_ptr )
{
    assert( critter_ptr );
    monster &critter = *critter_ptr;

    if( critter.type->id.is_null() ) { // Don't want to spawn null monsters o.O
        return false;
    }

    if( critter.type->has_flag( MF_VERMIN ) ) {
        // Don't spawn vermin, they aren't implemented yet
        return false;
    }

    if( const auto existing_mon_ptr = find( critter.abs_pos() ) ) {
        // We can spawn stuff on hallucinations, but we need to kill them first
        if( existing_mon_ptr->is_hallucination() ) {
            existing_mon_ptr->die( nullptr );
            // But don't remove - that would change the monster order and could segfault
        } else if( critter.is_hallucination() ) {
            return false;
        } else {
            debugmsg( "there's already a monster at %d,%d,%d", critter.bub_pos().x(), critter.bub_pos().y(),
                      critter.bub_pos().z() );
            return false;
        }
    }

    if( MonsterGroupManager::monster_is_blacklisted( critter.type->id ) ) {
        return false;
    }

    critter.spawn_order = next_spawn_order_++;
    monsters_list.emplace_back( critter_ptr );
    monsters_by_location[critter.abs_pos()] = critter_ptr;
    add_to_faction_map( critter_ptr );
    return true;
}

void Creature_tracker::add_to_faction_map( const shared_ptr_fast<monster> &critter_ptr )
{
    assert( critter_ptr );
    monster &critter = *critter_ptr;

    // Only 1 faction per mon at the moment.
    static const auto playerfaction = mfaction_str_id( "player" );
    const auto faction = critter.friendly == 0 ? critter.faction : mfaction_id( playerfaction );
    auto &members = monster_faction_map_[faction];
    faction_slots_[&critter] = { .faction = faction, .index = members.size() };
    members.push_back( critter_ptr );
}

void Creature_tracker::update_faction( const monster &critter )
{
    // find critter in monsters_list and obtain shared_ptr
    const auto critter_ptr = std::ranges::find_if( monsters_list,
    [&]( const shared_ptr_fast<monster> &ptr ) {
        return ptr.get() == &critter;
    } );
    if( critter_ptr == monsters_list.end() ) {
        debugmsg( "Tried to update faction for invalid monster %s", critter.name() );
        return;
    }

    // remove existing entry from monster_faction_map.
    // it's just a weak ptr, the shared_ptr is still valid through monsters_list.
    remove_from_faction_map( critter );

    // finally, rely on existing logic to re-add critter to the appropriate faction
    // in the monster_faction_map
    add_to_faction_map( *critter_ptr );
}

auto Creature_tracker::remove_from_faction_map( const monster &critter ) -> void
{
    const auto slot = faction_slots_.find( &critter );
    if( slot == faction_slots_.end() ) {
        return;
    }
    monster_faction_map_[slot->second.faction][slot->second.index].reset();
    faction_slots_.erase( slot );
    has_empty_faction_slots_ = true;
}

auto Creature_tracker::compact_faction_map() -> void
{
    if( !has_empty_faction_slots_ ) {
        return;
    }
    has_empty_faction_slots_ = false;
    for( auto &members : monster_faction_map_ | std::views::values ) {
        std::erase_if( members, []( const weak_ptr_fast<monster> &member ) { return member.expired(); } );
        for( auto i = std::size_t{ 0 }; i < members.size(); ++i ) {
            faction_slots_[members[i].lock().get()].index = i;
        }
    }
}

size_t Creature_tracker::size() const
{
    return monsters_list.size();
}

auto Creature_tracker::update_pos( const monster &critter, const tripoint_abs_ms &new_pos ) -> bool
{
    if( critter.is_dead() ) {
        // find ignores dead critters anyway, changing their position in the
        // monsters_by_location map is useless.
        remove_from_location_map( critter );
        return true;
    }

    if( const auto new_critter_ptr = find( new_pos ) ) {
        auto &othermon = *new_critter_ptr;
        if( othermon.is_hallucination() ) {
            othermon.die( nullptr );
        } else {
            debugmsg( "update_zombie_pos: wanted to move %s to %d,%d,%d, but new location already has %s",
                      critter.disp_name(),
                      new_pos.x(), new_pos.y(), new_pos.z(), othermon.disp_name() );
            return false;
        }
    }

    const auto iter = std::ranges::find_if( monsters_list,
    [&]( const shared_ptr_fast<monster> &ptr ) {
        return ptr.get() == &critter;
    } );
    if( iter != monsters_list.end() ) {
        monsters_by_location.erase( critter.abs_pos() );
        monsters_by_location[new_pos] = *iter;
        return true;
    } else {
        const auto old_pos = critter.abs_pos();
        // We're changing the x/y/z coordinates of a zombie that hasn't been added
        // to the game yet. `add` will update monsters_by_location for us.
        debugmsg( "update_zombie_pos: no %s at %d,%d,%d (moving to %d,%d,%d)",
                  critter.disp_name(),
                  old_pos.x(), old_pos.y(), old_pos.z(), new_pos.x(), new_pos.y(), new_pos.z() );
        // Rebuild cache in case the monster actually IS in the game, just bugged
        rebuild_cache();
        return false;
    }
}

void Creature_tracker::remove_from_location_map( const monster &critter )
{
    const auto pos_iter = monsters_by_location.find( critter.abs_pos() );
    if( pos_iter != monsters_by_location.end() && pos_iter->second.get() == &critter ) {
        monsters_by_location.erase( pos_iter );
        return;
    }

    // When it's not in the map at its current location, it might still be there under,
    // another location, so look for it.
    const auto iter = std::ranges::find_if( monsters_by_location,
    [&]( const decltype( monsters_by_location )::value_type & v ) {
        return v.second.get() == &critter;
    } );
    if( iter != monsters_by_location.end() ) {
        monsters_by_location.erase( iter );
    }
}

void Creature_tracker::remove( const monster &critter )
{
    const auto iter = std::ranges::find_if( monsters_list,
    [&]( const shared_ptr_fast<monster> &ptr ) {
        return ptr.get() == &critter;
    } );
    if( iter == monsters_list.end() ) {
        debugmsg( "Tried to remove invalid monster %s", critter.name() );
        return;
    }

    // Need to do this manually because the shared pointer containing critter is kept valid
    // within removed_ and so the weak pointer in monster_faction_map_ is also valid.
    remove_from_faction_map( critter );
    remove_from_location_map( critter );
    removed_.push_back( *iter );
    monsters_list.erase( iter );
}

void Creature_tracker::adopt_removed( Creature_tracker &other )
{
    std::ranges::move( other.monsters_list, std::back_inserter( removed_ ) );
    std::ranges::move( other.removed_, std::back_inserter( removed_ ) );
    other.clear();
}

void Creature_tracker::clear()
{
    monsters_list.clear();
    monsters_by_location.clear();
    monster_faction_map_.clear();
    faction_slots_.clear();
    has_empty_faction_slots_ = false;
    removed_.clear();
    next_spawn_order_ = 0;
}

void Creature_tracker::rebuild_cache()
{
    monsters_by_location.clear();
    monster_faction_map_.clear();
    faction_slots_.clear();
    has_empty_faction_slots_ = false;
    for( const shared_ptr_fast<monster> &mon_ptr : monsters_list ) {
        if( !mon_ptr ) {
            debugmsg( "Monster stored in creature cache was invalid." );
        } else {
            monsters_by_location[mon_ptr->abs_pos()] = mon_ptr;
            add_to_faction_map( mon_ptr );
        }
    }
}

void Creature_tracker::swap_positions( monster &first, monster &second )
{
    if( first.abs_pos() == second.abs_pos() ) {
        return;
    }

    // Either of them may be invalid!
    const auto first_iter = monsters_by_location.find( first.abs_pos() );
    const auto second_iter = monsters_by_location.find( second.abs_pos() );
    // implied: first_iter != second_iter

    shared_ptr_fast<monster> first_ptr;
    if( first_iter != monsters_by_location.end() ) {
        first_ptr = first_iter->second;
        monsters_by_location.erase( first_iter );
    }

    shared_ptr_fast<monster> second_ptr;
    if( second_iter != monsters_by_location.end() ) {
        second_ptr = second_iter->second;
        monsters_by_location.erase( second_iter );
    }
    // implied: (first_ptr != second_ptr) or (first_ptr == nullptr && second_ptr == nullptr)

    auto temp = second.bub_pos();
    second.spawn( first.bub_pos() );
    first.spawn( temp );

    // If the pointers have been taken out of the list, put them back in.
    if( first_ptr ) {
        monsters_by_location[first.abs_pos()] = first_ptr;
    }
    if( second_ptr ) {
        monsters_by_location[second.abs_pos()] = second_ptr;
    }
}

bool Creature_tracker::kill_marked_for_death()
{
    // Important: `Creature::die` must not be called after creature objects (NPCs, monsters) have
    // been removed, the dying creature could still have a pointer (the killer) to another creature.
    bool monster_is_dead = false;
    // Copy the list so we can iterate the copy safely *and* add new monsters from within monster::die
    // This happens for example with blob monsters (they split into two smaller monsters).
    const auto copy = monsters_list;
    for( const shared_ptr_fast<monster> &mon_ptr : copy ) {
        assert( mon_ptr );
        monster &critter = *mon_ptr;
        if( !critter.is_dead() ) {
            continue;
        }
        dbg( DL::Info ) << string_format( "cleanup_dead: critter %s hp:%d %s",
                                          critter.bub_pos().to_string(), critter.get_hp(), critter.name() );

        critter.die( nullptr );
        monster_is_dead = true;
    }

    return monster_is_dead;
}

void Creature_tracker::remove_dead()
{
    // Queued explosions must not keep raw source pointers to destroyed monsters.
    auto &explosions = explosion_handler::get_explosion_queue();
    // Can't use game::all_monsters() as it would not contain *dead* monsters.
    for( auto iter = monsters_list.begin(); iter != monsters_list.end(); ) {
        const monster &critter = **iter;
        if( critter.is_dead() ) {
            explosions.invalidate_source( &critter );
            remove_from_location_map( critter );
            remove_from_faction_map( critter );
            iter = monsters_list.erase( iter );
        } else {
            ++iter;
        }
    }

    for( const auto &mon_ptr : removed_ ) {
        explosions.invalidate_source( mon_ptr.get() );
    }
    removed_.clear();
    compact_faction_map();
}
