#pragma once

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <vector>

#include "coordinates.h"
#include "memory_fast.h"
#include "type_id.h"

class JsonIn;
class JsonOut;
class monster;

class Creature_tracker
{
    private:

        void add_to_faction_map( const shared_ptr_fast<monster> &critter );
        /// Empties the slot of `critter` in its faction. Does nothing when it is not a member.
        auto remove_from_faction_map( const monster &critter ) -> void;
        /// Drops the empty slots from every faction and keeps the order of the other members. Does
        /// nothing when no slot is empty.
        auto compact_faction_map() -> void;

        /// The members of each faction, in the order they were added. Monster plans walk the members
        /// in this order. Do not order them by address: memory addresses differ between runs.
        /// Removed members stay as empty slots until remove_dead() at the end of the turn.
        std::unordered_map<mfaction_id, std::vector<weak_ptr_fast<monster>>> monster_faction_map_;

        /// The place of a monster in @ref monster_faction_map_.
        struct faction_slot {
            mfaction_id faction;
            std::size_t index;
        };
        /// The slot of each faction member, to remove it without a search. Only look up monsters here.
        /// Never walk this map. Its order depends on the addresses.
        std::unordered_map<const monster *, faction_slot> faction_slots_;
        /// True when @ref monster_faction_map_ has empty slots for compact_faction_map() to drop.
        bool has_empty_faction_slots_ = false;

        /**
         * Creatures that get removed via @ref remove are stored here until the end of the turn.
         * This keeps the objects valid and they can still be accessed instead of causing UB.
         */
        std::vector<shared_ptr_fast<monster>> removed_;

    public:
        Creature_tracker();
        ~Creature_tracker();
        /**
         * Returns the monster at the given location.
         * If there is no monster, it returns a `nullptr`.
         * Dead monsters are ignored and not returned.
         */
        auto find( const tripoint_bub_ms &pos ) const -> shared_ptr_fast<monster>;
        auto find( const tripoint_abs_ms &pos ) const -> shared_ptr_fast<monster>;
        /**
         * Returns a temporary id of the given monster (which must exist in the tracker).
         * The id is valid until monsters are added or removed from the tracker.
         * The id remains valid through serializing and deserializing.
         * Use @ref from_temporary_id to get the monster pointer back. (The later may
         * return a nullptr if the given id is not valid.)
         */
        int temporary_id( const monster &critter ) const;
        shared_ptr_fast<monster> from_temporary_id( int id );
        /**
        * Adds the given monster to the tracker. @p critter must not be null.
         * If the operation succeeded, the monster pointer is now managed by this tracker.
         * @return Whether the operation was successful. It may fail if there is already
         * another monster at the location of the new monster.
         */
        bool add( const shared_ptr_fast<monster> &critter );
        // inform tracker layer that the existing critter has switched to a new faction
        void update_faction( const monster &critter );
        size_t size() const;
        /** Updates the position of the given monster to the given point. Returns whether the operation
         *  was successful. */
        auto update_pos( const monster &critter, const tripoint_abs_ms &new_pos ) -> bool;
        /** Removes the given monster from the Creature tracker, adjusting other entries as needed. */
        void remove( const monster &critter );
        /** Keeps every monster of @p other valid until this tracker's end-of-turn cleanup. */
        void adopt_removed( Creature_tracker &other );
        void clear();
        void rebuild_cache();
        /** Swaps the positions of two monsters */
        void swap_positions( monster &first, monster &second );
        /** Kills 0 hp monsters. Returns if it killed any. */
        bool kill_marked_for_death();
        /** Removes dead monsters from. Their pointers are invalidated. */
        void remove_dead();

        const std::vector<shared_ptr_fast<monster>> &get_monsters_list() const {
            return monsters_list;
        }

        void serialize( JsonOut &jsout ) const;
        void deserialize( JsonIn &jsin );

        const decltype( monster_faction_map_ ) &factions() const {
            return monster_faction_map_;
        }

    private:
        /// Number for the next added monster, see monster::spawn_order.
        int next_spawn_order_ = 0;
        std::vector<shared_ptr_fast<monster>> monsters_list;
        std::unordered_map<tripoint_abs_ms, shared_ptr_fast<monster>> monsters_by_location;
        /** Remove the monsters entry in @ref monsters_by_location */
        void remove_from_location_map( const monster &critter );
};

