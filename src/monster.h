#pragma once

#include <bitset>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "game/bodypart.h"
#include "calendar.h"
#include "character_id.h"
#include "color.h"
#include "creature.h"
#include "cursesdef.h"
#include "game/damage.h"
#include "effect.h"
#include "enums.h"
#include "item.h"
#include "game/location_ptr.h"
#include "location_vector.h"
#include "pldata.h"
#include "coordinates.h"
#include "math/point.h"
#include "type_id.h"
#include "units.h"
#include "value_ptr.h"
#include "monster_action.h"
#include "monster_plan.h"
#include "mtype.h"
#include "visitable.h"
#include "sounds.h"

class Character;
class JsonIn;
class JsonObject;
class JsonOut;
class effect;
class item;
class npc;
class player;
struct dealt_projectile_attack;
struct pathfinding_settings;
struct trap;
namespace food_lure
{
struct lure_tile;
} // namespace food_lure

template<typename T>
class detached_ptr;


enum class mon_trigger;

class mon_special_attack
{
    public:
        int cooldown = 0;
        bool enabled = true;

        void serialize( JsonOut &json ) const;
        // deserialize inline in monster::load due to backwards/forwards compatibility concerns
};

enum monster_attitude : int {
    MATT_NULL = 0,
    MATT_FRIEND,
    MATT_FPASSIVE,
    MATT_FLEE,
    MATT_IGNORE,
    MATT_FOLLOW,
    MATT_ATTACK,
    MATT_ZLAVE,
    MATT_UNKNOWN,
    NUM_MONSTER_ATTITUDES
};

template<>
struct enum_traits<monster_attitude> {
    static constexpr monster_attitude last = monster_attitude::NUM_MONSTER_ATTITUDES;
};

enum monster_effect_cache_fields {
    MOVEMENT_IMPAIRED = 0,
    FLEEING,
    VISION_IMPAIRED,
    PATHFINDING_OVERRIDE,
    NUM_MEFF
};

enum monster_horde_attraction {
    MHA_NULL = 0,
    MHA_ALWAYS,
    MHA_LARGE,
    MHA_OUTDOORS,
    MHA_OUTDOORS_AND_LARGE,
    MHA_NEVER,
    NUM_MONSTER_HORDE_ATTRACTION
};

class monster : public Creature, public location_visitable<monster>
{
        friend class editmap;
        friend location_visitable<monster>;
    public:
        monster();
        monster( const mtype_id &id );
        monster( const mtype_id &id, const tripoint_bub_ms &pos );
        monster( const monster & );
        ~monster() override;
        monster &operator=( const monster & ) = delete;
        monster &operator=( monster && ) = delete;

        bool is_monster() const override {
            return true;
        }
        monster *as_monster() override {
            return this;
        }
        const monster *as_monster() const override {
            return this;
        }

        void poly( const mtype_id &id );
        bool can_upgrade() const;
        void hasten_upgrade();
        int get_upgrade_time() const;
        void allow_upgrade();
        void try_upgrade( bool pin_time );
        /// Sets the day on which the next upgrade is due. A negative day rolls a new date from today.
        void set_upgrade_time( int day );
        /// Freezes or unfreezes upgrades. Types without an upgrade path stay frozen.
        void set_upgrades_enabled( bool enabled );
        /// Check if monster is ready to reproduce and do so if possible, refreshing baby timer.
        void try_reproduce();
        /// Immediatly spawn an offspring without mutating baby timer.
        void reproduce();
        void refill_udders();
        auto spawn( const tripoint_bub_ms &p ) -> void;
        creature_size get_size() const override;
        units::mass get_weight() const override;
        units::mass weight_capacity() const override;
        units::volume get_volume() const;
        int get_hp( const bodypart_id & ) const override;
        int get_hp() const override;
        int get_hp_max( const bodypart_id & ) const override;
        int get_hp_max() const override;
        int hp_percentage() const override;

        float get_mountable_weight_ratio() const;

        // Access
        std::string get_name() const override;
        std::string name( unsigned int quantity = 1 ) const; // Returns the monster's formal name
        std::string name_with_armor() const; // Name, with whatever our armor is called
        // the creature-class versions of the above
        std::string disp_name( bool possessive = false, bool capitalize_first = false ) const override;
        std::string skin_name() const override;
        void get_HP_Bar( nc_color &color, std::string &text ) const;
        std::pair<std::string, nc_color> get_attitude() const;
        int print_info( const catacurses::window &w, int vStart, int vLines, int column ) const override;

        nc_color basic_symbol_color() const override;
        nc_color symbol_color() const override;
        const std::string &symbol() const override;
        bool is_symbol_highlighted() const override;

        nc_color color_with_effects() const; // Color with fire, beartrapped, etc.

        std::string extended_description() const override;
        // Inverts color if inv==true
        bool has_flag( m_flag f ) const override; // Returns true if f is set (see mtype.h)
        bool can_see() const;      // MF_SEES and no MF_BLIND
        bool can_hear() const;     // MF_HEARS and no MF_DEAF
        bool can_submerge() const; // MF_AQUATIC or swims() or MF_NO_BREATH, and not MF_ELECTRONIC
        bool can_drown() const;    // MF_AQUATIC or swims() or MF_NO_BREATHE or flies()
        bool can_climb() const;         // climbs() or flies()
        bool digging() const override;  // digs() or can_dig() and diggable terrain
        bool can_dig() const;
        bool digs() const;
        bool flies() const;
        bool climbs() const;
        bool swims() const;
        // see Creature::sees
        bool sees( const Creature &critter ) const override;
        bool sees( const tripoint_bub_ms &t, bool is_player = false, int range_limit = 0,
                   double range_mod = 1 ) const override;
        // Returns false if the monster is stunned, has 0 moves or otherwise wouldn't act this turn
        bool can_act() const;
        int sight_range( int light_level ) const override;
        int spotting_range() const override;
        bool made_of( const material_id &m ) const override; // Returns true if it's made of m
        bool made_of_any( const std::set<material_id> &ms ) const override;
        bool made_of( phase_id p ) const; // Returns true if its phase is p

        bool avoid_trap( const tripoint_bub_ms &pos, const trap &tr ) const override;

        void serialize( JsonOut &json ) const;
        auto serialize_for_overmap( JsonOut &json ) const -> void;
        void deserialize( JsonIn &jsin );
        auto deserialize_from_overmap( JsonIn &jsin, const point_abs_om &om_pos,
                                       const tripoint_om_sm &submap_pos ) -> void;

        tripoint_bub_ms move_target(); // Returns point at the end of the monster's current plans
        Creature *attack_target(); // Returns the creature at the end of plans (if hostile)

        // Movement
        auto shift( point_rel_sm sm_shift ) -> void; // Shifts local navigation state after a submap shift

        void set_goal( const tripoint_bub_ms &p );
        // Updates current pos AND our plans
        bool is_wandering() const; // Returns true if we have no plans

        /**
         * Checks whether we can move to/through p. This does not account for bashing.
         *
         * This is used in pathfinding and ONLY checks the terrain. It ignores players
         * and monsters, which might only block this tile temporarily.
         * will_move_to() checks for impassable terrain etc
         * can_reach_to() checks for z-level difference.
         * can_move_to() is a wrapper for both of them.
         * can_squeeze_to() checks for vehicle holes.
         */
        bool can_move_to( const tripoint_bub_ms &p ) const;
        bool can_reach_to( const tripoint_bub_ms &p ) const;
        bool will_move_to( const tripoint_bub_ms &p ) const;
        bool can_squeeze_to( const tripoint_bub_ms &p ) const;

        bool will_reach( const point_bub_ms &p ); // Do we have plans to get to (x, y)?
        int  turns_to_reach( const point_bub_ms &p ); // How long will it take?

        // Go in a straight line to p
        void set_dest( const tripoint_bub_ms &p );
        // Reset our plans, we've become aimless.
        void unset_dest();

        /**
         * Set p as wander destination.
         *
         * This will cause the monster to slowly move towards the destination,
         * unless there is an overriding smell or plan.
         *
         * @param p Destination of monster's wanderings
         * @param f The priority of the destination, as well as how long we should
         *          wander towards there.
         */
        void wander_to( const tripoint_bub_ms &p, int f ); // Try to get to (x, y), we don't know
        // the route.  Give up after f steps.

        // How good of a target is given creature (checks for visibility).
        // Pass precalc_dist >= 0 to skip re-computing rl_dist_fast() internally
        // when the caller already has the distance.
        float rate_target( Creature &c, float best, bool smart = false,
                           int precalc_dist = -1 ) const;
        void plan();
        /**
         * Snapshot of alive creature pointers passed to compute_plan() so that
         * worker threads never call weak_ptr_fast::lock() (non-atomic, _S_single)
         * on the main thread's creature collections.  Build all snapshots serially
         * on the main thread before launching the parallel planning pass.
         * If a pointer is null, compute_plan() falls back to the live collections
         * or faction map — safe only on the main thread.
         */
        /// faction id → raw monster pointers; avoids weak_ptr_fast::lock() on workers. Ordered by id,
        /// because monster plans walk it and `std::unordered_map` order differs between standard
        /// libraries.
        using faction_snap_t = std::map<mfaction_id, std::vector<monster *>>;
        /// faction id → list of faction ids that are hostile to it (pre-filtered per tick). Ordered
        /// by id for the same reason as @ref faction_snap_t.
        using hostile_fac_map_t = std::map<mfaction_id, std::vector<mfaction_id>>;
        struct compute_plan_context {
            const std::vector<monster *> *monsters;
            const std::vector<npc *> *npcs;
            const faction_snap_t *faction_snap;
            const hostile_fac_map_t *hostile_fac_map;
            /// Lure food tiles; when null, compute_plan() scans the map itself (main thread only).
            const std::vector<food_lure::lure_tile> *lure_tiles;
            constexpr compute_plan_context() noexcept
                : monsters( nullptr ), npcs( nullptr ), faction_snap( nullptr ),
                  hostile_fac_map( nullptr ), lure_tiles( nullptr ) {}
            constexpr compute_plan_context( const std::vector<monster *> *m,
                                            const std::vector<npc *> *n,
                                            const faction_snap_t *fs,
                                            const hostile_fac_map_t *hfm,
                                            const std::vector<food_lure::lure_tile> *lt = nullptr )
            noexcept : monsters( m ), npcs( n ), faction_snap( fs ), hostile_fac_map( hfm ),
                lure_tiles( lt ) {}
        };

        /**
         * Pure planning pass: reads game state and returns a fully-described
         * plan without mutating *this.  Safe to call from a worker thread once
         * P-5 (thread-local RNG), P-6 (vision cache mutex), and ctx snapshots
         * are in place.
         */
        monster_plan_t compute_plan( const compute_plan_context &ctx = compute_plan_context{} ) const;
        /**
         * Commit phase: applies a previously computed plan to *this.
         * Must be called on the main thread — calls remove_effect(),
         * add_faction_anger(), trigger_character_aggro(), etc.
         */
        void apply_plan( const monster_plan_t &plan );

        /**
         * Decision pass: reads monster and world state to determine
         * the single action this monster intends to take.  const — no mutations
         * to *this.  Safe to call from a worker thread once the
         * same thread-safety preconditions as compute_plan() are met.
         *
         * Key constraint: must NOT call Pathfinding::route() (d_maps/d_maps_store
         * are global static, not thread-local.
         * Sets needs_repath = true in the returned action when a fresh A* is
         * needed; execute_action() performs the actual repath.
         */
        monster_action_t decide_action() const;

        /**
         * Execution pass: applies the action returned by decide_action().
         * Must run on the main thread (or a thread that has exclusive access to
         * this monster's position in the reservation map).
         *
         * Also handles the pre-move mutations that cannot be done in the const
         * decide pass (wandf decrement, move_effects, behavior oracle, etc.).
         * If a pre-move guard prevents movement (move_effects returns false,
         * drowning, etc.) the precomputed action is silently discarded and the
         * appropriate early-exit behavior is applied.
         *
         * process_triggers() and map::creature_in_field() are NOT called here;
         * the caller (game::monmove LOD-D) is responsible for those.
         */
        void execute_action( const monster_action_t &action );

        void move(); // Thin wrapper: decide_action() → execute_action()
        void footsteps( const tripoint_bub_ms &p ); // noise made by movement
        void shove_vehicle( const tripoint_bub_ms &remote_destination,
                            const tripoint_bub_ms &nearby_destination ); // shove vehicles out of the way

        // check if the given square could drown a drownable monster
        bool is_aquatic_danger( const tripoint_bub_ms &at_pos );

        // check if a monster at a position will drown and kill it if necessary
        // returns true if the monster dies
        // chance is the one_in( chance ) that the monster will drown
        bool die_if_drowning( const tripoint_bub_ms &at_pos, int chance = 1 );

        tripoint_bub_ms scent_move() const;
        int calc_movecost( const tripoint_bub_ms &f, const tripoint_bub_ms &t ) const;
        int calc_climb_cost( const tripoint_bub_ms &f, const tripoint_bub_ms &t ) const;

        bool is_immune_field( const field_type_id &fid ) const override;

        /**
         * Attempt to move to p.
         *
         * If there's something blocking the movement, such as infinite move
         * costs at the target, an existing NPC or monster, this function simply
         * aborts and does nothing.
         *
         * @param p Destination of movement
         * @param force If this is set to true, the movement will happen even if
         *              there's currently something, else than a creature, blocking the destination.
         * @param step_on_critter If this is set to true, the movement will happen even if
         *              there's currently a creature blocking the destination.
         *
         * @param stagger_adjustment is a multiplier for move cost to compensate for staggering.
         *
         * @return true if movement successful, false otherwise
         */
        bool move_to( const tripoint_bub_ms &p, bool force = false, bool step_on_critter = false,
                      float stagger_adjustment = 1.0 );

        /**
         * Attack any enemies at the given location.
         *
         * Attacks only if there is a creature at the given location towards
         * we are hostile.
         *
         * @return true if something was attacked, false otherwise
         */
        bool attack_at( const tripoint_bub_ms &p );

        /**
         * Try to smash/bash/destroy your way through the terrain at p.
         *
         * @return true if we destroyed something, false otherwise.
         */
        bool bash_at( const tripoint_bub_ms &p );

        /**
         * Try to push away whatever occupies p, then step in.
         * May recurse and try to make the creature at p push further.
         *
         * @param p Location of pushed object
         * @param boost A bonus on the roll to represent a horde pushing from behind
         * @param depth Number of recursions so far
         *
         * @return True if we managed to push something and took its place, false otherwise.
         */
        bool push_to( const tripoint_bub_ms &p, int boost, size_t depth );

        /** Returns innate monster bash skill, without calculating additional from helpers */
        int bash_skill() const;
        int bash_estimate( const tripoint_bub_ms &target ) const;
        /** Returns ability of monster and any cooperative helpers to
         * bash the designated target.  **/
        int group_bash_skill( const tripoint_bub_ms &target ) const;

        void stumble();
        void knock_back_to( const tripoint_bub_ms &to ) override;

        // Combat
        bool is_fleeing( Character &who ) const; // True if we're fleeing
        auto attitude( const Character *u = nullptr ) const -> monster_attitude; // See the enum above
        auto generic_npc_attitude_to( const mfaction_id &who_faction ) const -> Attitude;
        Attitude attitude_to( const Creature &other ) const override;
        void process_triggers(); // Process things that anger/scare us

        bool is_underwater() const override;
        bool is_on_ground() const override;
        bool is_warm() const override;
        bool in_species( const species_id &spec ) const override;

        bool has_weapon() const override;
        bool is_dead_state() const override; // check if we should be dead or not
        bool is_elec_immune() const override;
        bool is_immune_effect( const efftype_id & ) const override;
        bool is_immune_damage( damage_type ) const override;

        bool uncanny_dodge() override;

        resistances resists() const;
        void absorb_hit( const bodypart_id &bp, damage_instance &dam ) override;
        bool block_hit( Creature *source, bodypart_id &bp_hit, damage_instance &d ) override;
        bool block_ranged_hit( Creature *source, bodypart_id &bp_hit, damage_instance &d ) override;
        void melee_attack( Creature &target );
        void melee_attack( Creature &target, float accuracy );
        void melee_attack( Creature &p, bool ) = delete;
        using Creature::deal_projectile_attack;
        void deal_projectile_attack( Creature *source, item *source_weapon,
                                     dealt_projectile_attack &attack, bool manual_retaliation );
        void deal_projectile_attack( Creature *source, item *source_weapon,
                                     dealt_projectile_attack &attack ) override;
        void deal_projectile_attack( Creature *source, dealt_projectile_attack &attack ) override;
        void apply_damage( Creature *source, item *source_weapon, item *source_projectile, bodypart_id bp,
                           int dam,
                           bool bypass_med = false ) override;
        void apply_damage( Creature *source, item *source_weapon, bodypart_id bp, int dam,
                           bool bypass_med = false ) override;
        void apply_damage( Creature *source, bodypart_id bp, int dam,
                           bool bypass_med = false ) override;
        // create gibs/meat chunks/blood etc all over the place, does not kill, can be called on a dead monster.
        void explode();
        // Let the monster die and let its body explode into gibs
        void die_in_explosion( Creature *source );
        /**
         * Flat addition to the monsters @ref hp. If `overheal` is true, this is not capped by max hp.
         * Returns actually healed hp.
         */
        int heal( int delta_hp, bool overheal = false );
        /**
         * Directly set the current @ref hp of the monster (not capped at the maximal hp).
         * You might want to use @ref heal / @ref apply_damage or @ref deal_damage instead.
         */
        void set_hp( int hp );

        /** Processes monster-specific effects before calling Creature::process_effects(). */
        void process_effects_internal() override;

        /** Returns true if the monster has its movement impaired */
        bool movement_impaired();
        /** Processes effects which may prevent the monster from moving (bear traps, crushed, etc.).
         *  Returns false if movement is stopped. */
        bool move_effects( bool attacking ) override;
        /** Performs any monster-specific modifications to the arguments before passing to Creature::add_effect(). */
        void add_effect( const efftype_id &eff_id, const time_duration &dur, const bodypart_str_id &bp,
                         int intensity = 0, bool force = false, bool deferred = false ) override;
        void add_effect( const efftype_id &eff_id, const time_duration &dur );
        // Use the bodypart_str_id variant instead
        void add_effect( const efftype_id &eff_id, const time_duration &dur, body_part bp,
                         int intensity = 0, bool force = false, bool deferred = false ) = delete;
        /** Returns a std::string containing effects for descriptions */
        std::string get_effect_status() const;

        float power_rating() const override;
        float speed_rating() const override;

        int get_worn_armor_val( damage_type dt ) const;
        int  get_armor_cut( bodypart_id bp ) const override; // Natural armor, plus any worn armor
        int  get_armor_bash( bodypart_id bp ) const override; // Natural armor, plus any worn armor
        int  get_armor_bullet( bodypart_id bp ) const override; // Natural armor, plus any worn armor
        int  get_armor_type( damage_type dt, bodypart_id bp ) const override;

        float get_hit_base() const override;
        float get_dodge_base() const override;

        float  get_dodge() const override;       // Natural dodge, or 0 if we're occupied
        float  get_melee() const override;
        float  hit_roll() const;  // For the purposes of comparing to player::dodge_roll()
        float  dodge_roll() override;  // For the purposes of comparing to player::hit_roll()

        int get_grab_strength() const; // intensity of grabbed effect
        int get_uncanny_dodge_cost()
        const; // moves cost for uncanny dodge, if the monster can uncanny dodge

        monster_horde_attraction get_horde_attraction();
        void set_horde_attraction( monster_horde_attraction mha );
        bool will_join_horde( int size );

        /** Returns multiplier on fall damage at low velocity (knockback/pit/1 z-level, not 5 z-levels) */
        float fall_damage_mod() const override;
        /** Deals falling/collision damage with terrain/creature at pos */
        int impact( int force, const tripoint_bub_ms &pos ) override;

        bool has_grab_break_tec() const override;

        float stability_roll() const override;
        void on_hit( Creature *source, bodypart_id bp_hit,
                     dealt_projectile_attack const *proj = nullptr, bool manual_retaliation = false );
        void on_hit( Creature *source, bodypart_id bp_hit,
                     dealt_projectile_attack const *proj = nullptr ) override;
        void on_damage_of_type( int amt, damage_type dt, const bodypart_id &bp ) override;

        /// Whether the current type and this instance both contain the attack.
        auto has_special_attack( const std::string &attack_id ) const -> bool;
        /// Checks only enabled state and zero cooldown, not targeting or actor prerequisites.
        auto special_attack_ready( const std::string &attack_id ) const -> bool;
        /// Calls a ready actor once and resets its cooldown only if it reports use.
        /// Does not apply the AI scheduler's pacified/hallucination restrictions.
        /// On success marks the special budget for this action as spent, so the stock
        /// scheduler skips its own pick for the remainder of the same monster::move().
        auto use_special_attack( const std::string &attack_id ) -> bool;
        /// Every attack ID the current type defines and this instance tracks, sorted.
        auto special_attack_ids() const -> std::vector<std::string>;
        /// Whether the attack is enabled. False for attacks this monster does not have.
        auto special_attack_enabled( const std::string &attack_id ) const -> bool;
        /// Enables or disables an attack without touching its cooldown.
        auto set_special_attack_enabled( const std::string &attack_id, bool enabled ) -> void;
        /// Sets the remaining cooldown, clamped to 0. No-op for attacks it does not have.
        auto set_special_attack_cooldown( const std::string &attack_id, int turns ) -> void;
        /// Remaining cooldown, or nullopt for attacks this monster does not have.
        auto get_special_attack_cooldown( const std::string &attack_id ) const -> std::optional<int>;
        /// Whether this action's one special attack has already been spent.
        auto special_attack_budget_spent() const -> bool { return special_attack_spent; }
        /// Frees the budget for a deliberate second attack in the same action.
        /// Called at the start of monster::move(); Lua must ask for it by name.
        auto clear_special_attack_budget() -> void { special_attack_spent = false; }

        /** Resets a given special to its monster type cooldown value */
        void reset_special( const std::string &special_name );
        /** Resets a given special to a value between 0 and its monster type cooldown value. */
        void reset_special_rng( const std::string &special_name );
        /** Sets a given special to the given value */
        void set_special( const std::string &special_name, int time );
        /** Sets the enabled flag for the given special to false */
        void disable_special( const std::string &special_name );
        /** Sets the enabled flag for the given special to true */
        void enable_special( const std::string &special_name );
        /** Return the lowest cooldown for an enabled special */
        int shortest_special_cooldown() const;

        void process_turn() override;
        /** Batch catchup: analytically simulate @p n missed turns. */
        void batch_turns( int n ) override;
        /** Resets the value of all bonus fields to 0, clears special effect flags. */
        void reset_bonuses() override;
        /** Resets stats, and applies effects in an idempotent manner */
        void reset_stats() override;

        void die( Creature *killer ) override; //this is the die from Creature, it calls kill_mo
        void erase() override;
        void drop_items_on_death();
        void drop_monster_weapon();

        // Other
        /**
         * Makes this monster into a fungus version
         * Returns false if no such monster exists
         * Returns true if monster is immune to spores, or if it has been fungalized
         */
        bool make_fungus();
        void make_friendly();
        /** Makes this monster an ally of the given monster. */
        void make_ally( const monster &z );
        // makes this monster a pet of the player
        void make_pet();

        void make_pet( Character &actor );

        // check if this monster is a pet of the player
        bool is_pet() const;

        character_id bonded_character_id; // id of bonded character ( for save/load )
        void on_pet_bonding( Character *ch );

        // Add an item to inventory
        void add_item( detached_ptr<item> &&it );
        // check mech power levels and modify it.
        bool use_mech_power( int amt );
        bool check_mech_powered() const;
        int mech_str_addition() const;

        void process_items();

        const std::vector<item *> &get_items() const;
        detached_ptr<item> remove_item( item *it );
        location_vector<item>::iterator remove_item( location_vector<item>::iterator &it,
                detached_ptr<item> *result = nullptr );
        std::vector<detached_ptr<item>> clear_items();
        void drop_items();

        void drop_items( const tripoint_bub_ms &p );

        /**
         * Makes monster react to heard sound
         *
         * @param source Sound event of the source sound.
         * @param heard_vol Volume in mdB spl heard by the creature
         * @param ambient Ambient volume in mdB spl
         * @param reinforce_source Is the monster reinforcing the sound source, or should significantly prioritize heading to this sound over others?
         * @param afraid_of_source Is the monster afraid of the sound source, fleeing it regardless of moral?
         */
        void hear_sound( const sound_event &source, const short heard_vol, const short ambient,
                         const bool reinforce_source = false, const bool afraid_of_source = false );

        bool is_hallucination() const override;    // true if the monster isn't actually real

        field_type_id bloodType() const override;
        field_type_id gibType() const override;

        using Creature::add_msg_if_npc;
        void add_msg_if_npc( const std::string &msg ) const override;
        void add_msg_if_npc( const game_message_params &params, const std::string &msg ) const override;
        using Creature::add_msg_player_or_npc;
        void add_msg_player_or_npc( const std::string &player_msg,
                                    const std::string &npc_msg ) const override;
        void add_msg_player_or_npc( const game_message_params &params, const std::string &player_msg,
                                    const std::string &npc_msg ) const override;

        // TEMP VALUES
        tripoint_bub_ms wander_pos; // Wander destination - Just try to move in that direction
        int wandf;           // Urge to wander - Increased by sound, decrements each move
        // Whether the last plan aimed the monster at food.  Not persisted; a loaded monster finds
        // its food again on its next search turn.
        bool heading_to_food = false;
        /// Number the creature tracker gave the monster when it added it. Not saved: a load
        /// numbers monsters again in load order. Use it in place of the address to spread work
        /// over turns.
        int spawn_order = 0;

        // LOD-1 scheduling: game turn on which this monster next enters the
        // move loop.  Default 0 → eligible immediately on first turn after
        // load.  Not persisted — 0 on load is safe (all monsters become
        // eligible on the first turn, which is correct).
        int next_turn = 0;

        // LOD tier assigned by game::tier_assign_all() on normal monmove passes.
        //   0 = Full   (≤20 tiles from player, or has an active target)
        //   1 = Coarse (20–60 tiles: reuse cached path, skip faction queries)
        //   2 = Macro  (>60 tiles: single Manhattan step every MACRO_INTERVAL)
        // Transient — not saved or loaded; activity skips may reuse stale tiers
        // within one fixed-window batch.
        int8_t lod_tier     = 0;
        int     lod_cooldown = 0;  // turns remaining before demotion is allowed


        Character *mounted_player = nullptr; // player that is mounting this creature
        character_id mounted_player_id; // id of player that is mounting this creature ( for save/load )
        character_id dragged_foe_id; // id of character being dragged by the monster
        units::mass get_carried_weight() const;
        units::volume get_carried_volume() const;

        enchantment_vision_id special_seen_with;
        // DEFINING VALUES
        // Is the monster friendly to the player.
        // 0 = hostile
        // -1 = Permanantly friendly/pet/allied
        // >0 = freindly for x turns
        int friendly;
        int training_level = 0;
        int pet_bond_level = 0;
        static constexpr int pet_bond_max_level = 10;
        int anger = 0;
        int morale = 0;
        // Per-npcmove-pass cache of attitude_to() result for a generic NPC (no special traits).
        // Valid when cached_npc_attitude_epoch == g_npcmove_attitude_epoch and
        // cached_npc_attitude_faction matches the assessing NPC's monster faction.
        uint32_t cached_npc_attitude_epoch = 0;
        mfaction_id cached_npc_attitude_faction;
        Attitude cached_npc_attitude = A_NEUTRAL;
        std::unordered_map<mfaction_id, int> faction_anger;  //< Per-faction anger tracking
        // Our faction (species, for most monsters)
        mfaction_id faction;
        // If we're related to a mission
        int mission_id;
        const mtype *type;
        // If true, don't spawn loot items as part of death.
        bool no_extra_death_drops;
        // If true, monster dies quietly and leaves no corpse.
        bool no_corpse_quiet = false;
        // Turned to false for simulating monsters during distant missions so they don't drop in sight.
        bool death_drops = true;
        bool is_dead() const;
        bool made_footstep;
        // Returns true if this is a nemesis monster from the hunted scenario.
        bool is_nemesis() const;
        // If we're unique
        std::string unique_name;
        bool hallucination;
        // abstract for a fish monster representing a hidden stock of population in that area.
        int fish_population = 1;

        auto setpos( const tripoint_bub_ms &p ) -> void override;
        auto setpos( const tripoint_abs_ms &p ) -> void override;
        auto bub_pos() const -> tripoint_bub_ms override;
        auto abs_pos() const -> tripoint_abs_ms override;
        auto get_dimension() const -> const dimension_id &override {
            return dimension_id_;
        }
        auto set_dimension( const dimension_id &dim_id ) -> void override {
            if( dimension_id_ != dim_id ) {
                dimension_id_ = dim_id;
                invalidate_mapbuffer_cache();
            }
        }

        short ignoring;

        bool aggro_character = true;

        std::optional<time_point> lastseen_turn;

        // Stair data.
        int staircount;

        // Ammunition if we use a gun.
        std::map<itype_id, int> ammo;
        auto ammo_slot_items( const itype_id &ammo_id ) const -> std::vector<itype_id>;
        auto ammo_capacity_for_slot( const itype_id &ammo_id ) const -> int;
        auto ammo_count_for_slot( const itype_id &ammo_id ) const -> int;
        auto loaded_ammo_for_slot( const itype_id &ammo_id ) const -> itype_id;

        /**
         * Convert this monster into an item (see @ref mtype::revert_to_itype).
         * Only useful for robots and the like, the monster must have at least
         * a non-empty item id as revert_to_itype.
         */
        detached_ptr<item> to_item() const;
        /**
         * Initialize values like speed / hp from data of an item.
         * This applies to robotic monsters that are spawned by invoking an item (e.g. turret),
         * and to reviving monsters that spawn from a corpse.
         */
        void init_from_item( const item &itm );

        time_point last_updated = calendar::turn_zero;
        /**
         * Do some cleanup and caching as monster is being unloaded from map.
         */
        void on_unload();
        /**
         * Retroactively update monster.
         * Call this after a preexisting monster has been placed on map.
         * Don't call for monsters that have been freshly created, it may cause
         * the monster to upgrade itself into another monster type.
         */
        void on_load();

        const pathfinding_settings &get_legacy_pathfinding_settings() const override;
        std::set<tripoint_bub_ms> get_legacy_path_avoid() const override;

        std::pair<PathfindingSettings, RouteSettings> get_pathfinding_pair() const override;

        /// Legacy pathfinding settings with `avoid_sharp`/`avoid_traps` derived from
        /// MF_AVOID_DANGER_1/2 using the same gating `will_move_to()` applies to single
        /// steps, so a planned route goes around tiles the monster would refuse to enter.
        auto get_legacy_pathfinding_settings_avoiding_hazards() const -> pathfinding_settings;

        // Discard the cached movement path so the monster replans on its next turn.
        void clear_path() {
            path.clear();
            repath_requested = false;
        }

        // summoned monsters via spells
        void set_summon_time( const time_duration &length );
        // handles removing the monster if the timer runs out
        void decrement_summon_timer();

        item *get_tack_item() const;
        detached_ptr<item> set_tack_item( detached_ptr<item> &&to );
        detached_ptr<item> remove_tack_item( );

        item *get_tied_item() const;

        detached_ptr<item> set_tied_item( detached_ptr<item> &&to );
        detached_ptr<item> remove_tied_item( );

        item *get_armor_item() const;
        detached_ptr<item> set_armor_item( detached_ptr<item> &&to );
        detached_ptr<item> remove_armor_item( );

        item *get_storage_item() const;

        detached_ptr<item> set_storage_item( detached_ptr<item> &&to );
        detached_ptr<item> remove_storage_item( );

        item *get_battery_item() const;
        detached_ptr<item> set_battery_item( detached_ptr<item> &&to );
        detached_ptr<item> remove_battery_item( );

        void add_corpse_component( detached_ptr<item> &&it );
        detached_ptr<item> remove_corpse_component( item &it );
        std::vector<detached_ptr<item>> remove_corpse_components();

        // Faction-specific anger tracking
        void add_faction_anger( mfaction_id target_faction, int amount );
        auto get_faction_anger( mfaction_id target_faction ) const -> int;

        const lua_monster_callback_actor *get_lua_callbacks() const;

        std::set<m_flag> monster_flags;


    private:
        auto action_move_factor() const -> int override;

        // ID of the dimension this monster belongs to.  Empty = primary dimension.
        // Persisted across saves so cross-dimension LOD assignment survives reload.
        dimension_id dimension_id_;

        void process_trigger( mon_trigger trig, int amount );
        void process_trigger( mon_trigger trig, const std::function < auto() -> int > &amount_func );
        void process_trigger( mon_trigger trig, int amount, mfaction_id target_faction );
        void process_trigger( mon_trigger trig, const std::function < auto() -> int > &amount_func,
                              mfaction_id target_faction );

        void trigger_character_aggro( const char *reason );
        void trigger_character_aggro_chance( int chance, const char *reason );

        location_vector<item> corpse_components; // Hack to make bionic corpses generate CBMs on death

    private:
        struct legacy_position_context {
            point_abs_om om_pos;
            tripoint_om_sm submap_pos;
        };

        int hp;
        std::map<std::string, mon_special_attack> special_attacks;
        /// Per-action special attack budget, set by use_special_attack(). The stock scheduler
        /// consumes it on read, and monster::move() clears it at the top of every action.
        /// Transient, never serialized.
        bool special_attack_spent = false;
        /// Reentrancy guard for use_special_attack(). Transient, never serialized.
        bool dispatching_special_attack = false;
        /// Reentrancy guard for the Lua attitude hook. Transient, never serialized.
        mutable bool evaluating_lua_attitude = false;
        // Absolute map-square position for active and overmap-stored monsters.
        tripoint_abs_ms pos_abs;
        tripoint_bub_ms goal;
        bool dead;
        /** Legacy loading logic for monsters that are packing ammo. **/
        void normalize_ammo( int old_ammo );
        /** Normal upgrades **/
        int next_upgrade_time();
        bool upgrades;
        int upgrade_time;
        /// Stops an evolution hook from starting a second upgrade of the same monster.
        bool is_upgrading = false;
        bool reproduces;
        std::optional<time_point> baby_timer;
        time_point udder_timer;
        monster_horde_attraction horde_attraction;
        /** Found path. Note: Not used by monsters that don't pathfind! **/
        std::vector<tripoint_bub_ms> path;
        bool repath_requested = false;
        std::bitset<NUM_MEFF> effect_cache;
        std::optional<time_duration> summon_time_limit = std::nullopt;


        player *find_dragged_foe();
        void nursebot_operate( player *dragged_foe );

    protected:
        bool has_processable_items = false;
        location_ptr<item, false> tied_item; // item used to tie the monster
        location_ptr<item, false> tack_item; // item representing saddle and reins and such
        location_ptr<item, false> armor_item; // item of armor the monster may be wearing
        location_ptr<item, false> storage_item; // storage item for monster carrying items
        location_ptr<item, false> battery_item; // item to power mechs
        location_vector<item> inv; // Inventory
        auto store( JsonOut &json, bool include_local_state ) const -> void;
        auto load( const JsonObject &data,
                   const std::optional<legacy_position_context> &legacy_context = std::nullopt ) -> void;

        /** Processes monster-specific effects of an effect. */
        void process_one_effect( effect &it, bool is_new ) override;
};
