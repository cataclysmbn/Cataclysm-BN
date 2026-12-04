#pragma once

#include "activity/player_activity_ptr.h"
#include "character/bionics.h"
#include "character/character_id.h"
#include "character/creature.h"
#include "character/mutation.h"
#include "character/pldata.h"
#include "game/bodypart.h"
#include "game/calendar.h"
#include "game/damage.h"
#include "game/game_constants.h"
#include "item/inventory.h"
#include "item/item.h"
#include "item/item_handling_util.h"
#include "item/stomach.h"
#include "item/visitable.h"
#include "math/coordinates.h"
#include "math/point.h"
#include "math/weighted_list.h"
#include "monster/mtype.h"
#include "platform/cursesdef.h"
#include "ui/action.h"
#include "ui/color.h"
#include "units/units.h"
#include "utils/enum_int_operators.h"
#include "utils/enums.h"
#include "utils/flat_set.h"
#include "utils/memory_fast.h"
#include "utils/pimpl.h"
#include "utils/ret_val.h"
#include "utils/safe_reference.h"
#include "utils/string_formatter.h"
#include "utils/type_id.h"

#include <array>
#include <bitset>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class JsonIn;
class JsonObject;
class JsonOut;
class SkillLevel;
class SkillLevelMap;
class bionic_collection;
class character_martial_arts;
class faction;
class ma_technique;
class known_magic;
class player;
class player_activity;
class player_morale;
class vehicle;
class monster;
class weather_manager;
struct bionic;
struct char_encumbrance_data;
struct construction;
struct consumption_history_t;
struct dealt_projectile_attack;
struct islot_comestible;
struct itype;
struct mutation_branch;
struct pathfinding_settings;
struct points_left;
struct trap;
template <typename E> struct enum_traits;


enum class recipe_filter_flags : int;
class craft_command;
class recipe;
class recipe_subset;
struct requirement_data;
struct item_comp;
struct tool_comp;

enum class character_stat : char;

constexpr int MAX_CLAIRVOYANCE = 40;

static const std::string DEFAULT_HOTKEYS(
    "1234567890abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");

using recipe_filter = std::function<bool(const recipe& r)>;

/**
 * Nutrition overrides requested by Lua consume callbacks
 * (see `lua_iconsume_actor` and the `on_character_try_consume` hook).
 * A nullopt member means "use the value computed from the item".
 */
struct consume_overrides {
    std::optional<int> kcal;
    std::optional<int> thirst;
    std::optional<int> fun;
    std::optional<int> fun_max;
    /** Skips the human-flesh (cannibalism) consequence check in will_eat. */
    bool skip_cannibalism = false;
};

enum vision_modes {
    DEBUG_NIGHTVISION,
    NV_GOGGLES,
    ENV_GOGGLES,
    BIRD_EYE,
    URSINE_VISION,
    BOOMERED,
    DARKNESS,
    IR_VISION,
    VISION_CLAIRVOYANCE,
    VISION_CLAIRVOYANCE_PLUS,
    VISION_CLAIRVOYANCE_SUPER,
    NUM_VISION_MODES
};

enum npc_ai_info : size_t {
    ideal_weapon_value = 0,
    reloadables,
    reloadable_cbms,
    range,
    num_npc_ai_info,
};

enum character_movemode : int { CMM_WALK = 0, CMM_RUN, CMM_CROUCH, CMM_PRONE, CMM_COUNT };

template <> struct enum_traits<character_movemode> {
    static constexpr auto last = character_movemode::CMM_COUNT;
};

enum class fatigue_levels : int { tired = 191, dead_tired = 383, exhausted = 575, massive = 1000 };

DEFINE_INTEGER_OPERATORS(fatigue_levels)

const std::unordered_map<std::string, fatigue_levels> fatigue_level_strs = {
    {{"TIRED", fatigue_levels::tired},
     {"DEAD_TIRED", fatigue_levels::dead_tired},
     {"EXHAUSTED", fatigue_levels::exhausted},
     {"MASSIVE_FATIGUE", fatigue_levels::massive}}};

// Sleep deprivation is defined in minutes, and although most calculations scale linearly,
// maluses are bestowed only upon reaching the tiers defined below.
enum class sleep_deprivation_levels : int {
    harmless = 2 * 24 * 60,
    minor = 3 * 24 * 60,
    serious = 4 * 24 * 60,
    major = 5 * 24 * 60,
    massive = 6 * 24 * 60
};

DEFINE_INTEGER_OPERATORS(sleep_deprivation_levels)

enum class thirst_levels : int {
    turgid = INT_MIN,
    hydrated = 0,
    slaked = 60,
    thirsty = 120,
    very_thirsty = 240,
    dehydrated = 480,
    parched = 600,
    dead = 1200
};

DEFINE_INTEGER_OPERATORS(thirst_levels)

// This tries to represent both rating and
// character's decision to respect said rating
enum class edible_rating {
    // Edible or we pretend it is
    edible,
    // Not food at all
    inedible,
    // Not food because mutated mouth/system
    inedible_mutation,
    // You can eat it, but it will hurt morale
    allergy,
    // Smaller allergy penalty
    allergy_weak,
    // Cannibalism (unless psycho/cannibal)
    cannibalism,
    // Rotten or not rotten enough (for saprophages)
    rotten,
    // Can provoke vomiting if you already feel nauseous.
    nausea,
    // We did overeat, cramming more will surely cause vomiting.
    bloated,
    // We can eat this, but we'll overeat
    too_full,
    // Some weird stuff that requires a tool we don't have
    no_tool
};

enum class rechargeable_cbm { none = 0, reactor, furnace, other };

struct special_attack {
    std::string text;
    damage_instance damage;
};

struct needs_rates {
    float thirst = 0.0f;
    float hunger = 0.0f;
    float fatigue = 0.0f;
    float recovery = 0.0f;
};

struct char_trait_data {
    /** Whether the mutation is activated. */
    bool powered = false;
    /** Key to select the mutation in the UI. */
    char key = ' ';
    /**
     * Time (in turns) until the mutation increase hunger/thirst/fatigue according
     * to its cost (@ref mutation_branch::cost). When those costs have been paid, this
     * is reset to @ref mutation_branch::cooldown.
     */
    int charge = 0;
    bool show_sprite = true;
    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);
};

struct mutation_collection: std::unordered_map<trait_id, char_trait_data> {};
using mutation = std::pair<const trait_id, char_trait_data>;
using enchantment_source =
    std::variant<std::monostate, const item*, const mutation*, const bionic*>;

struct mountable_status {
    bool mountable;
    bool skills;
    bool size;
    bool carry_weight;

    inline auto can_mount() const -> bool { return mountable && skills && size && carry_weight; };
};

/** @relates ret_val */
template <>
struct ret_val<edible_rating>::default_success
    : public std::integral_constant<edible_rating, edible_rating::edible> {};

/** @relates ret_val */
template <>
struct ret_val<edible_rating>::default_failure
    : public std::integral_constant<edible_rating, edible_rating::inedible> {};

class Character: public Creature, public location_visitable<Character> {
public:
    friend visitable;
    friend location_visitable;

    Character(const Character&) = delete;
    auto operator=(const Character&) -> Character& = delete;
    Character(Character&&) noexcept;
    auto operator=(Character&&) noexcept -> Character&;
    // Swaps the data of this Character and "other" using "tmp" for temporary storage.
    // Leaves "tmp" in an undefined state.
    void swap_character(Character& other, Character& tmp);
    ~Character() override;

    // Move ctor and move operator= common stuff
    // Avoids huge copypaste, without having to use operator= in ctor
    // (operator= in ctor is different behavior from copypaste)
    void move_operator_common(Character&&) noexcept;

    auto as_character() -> Character* override { return this; }
    auto as_character() const -> const Character* override { return this; }

    auto getID() const -> character_id;
    // sets the ID, will *only* succeed when the current id is not valid
    // allows forcing a -1 id which is required for templates to not throw errors
    void setID(character_id i, bool force = false);

    /** Returns true if the character should be dead */
    auto is_dead_state() const -> bool override;
    /** Invalidates the cached dead state, forcing recomputation on next is_dead_state() call */
    void reset_cached_dead_state();

protected:
    mutable std::optional<bool> cached_dead_state;

public:
    void set_part_hp_cur(const bodypart_id& id, int set) override;
    void set_part_hp_max(const bodypart_id& id, int set) override;

    void mod_part_hp_cur(const bodypart_id& id, int mod) override;
    void mod_part_hp_max(const bodypart_id& id, int mod) override;

    void set_all_parts_hp_cur(int set) override;

    void mod_all_parts_hp_cur(int mod) override;

    auto bloodType() const -> field_type_id override;
    auto gibType() const -> field_type_id override;
    auto is_warm() const -> bool override;
    auto in_species(const species_id& spec) const -> bool override;
    // Turned to false for simulating NPCs on distant missions so they don't drop all their gear in
    // sight
    bool death_drops = true;
    // Is currently in control of a vehicle
    bool controlling_vehicle = false;
    auto symbol() const -> const std::string& override;

    // Character stats
    // TODO: Make those protected
    int str_max = 0;
    int dex_max = 0;
    int int_max = 0;
    int per_max = 0;

    int str_cur = 0;
    int dex_cur = 0;
    int int_cur = 0;
    int per_cur = 0;

    // The prevalence of getter, setter, and mutator functions here is partially
    // a result of the slow, piece-wise migration of the player class upwards into
    // the character class. As enough logic is moved upwards to fully separate
    // utility upwards out of the player class, as many of these as possible should
    // be eliminated to allow for proper code separation. (Note: Not "all", many").
    /** Getters for stats exclusive to characters */
    virtual auto get_str() const -> int;
    virtual auto get_dex() const -> int;
    virtual auto get_per() const -> int;
    virtual auto get_int() const -> int;

    virtual auto get_str_base() const -> int;
    virtual auto get_dex_base() const -> int;
    virtual auto get_per_base() const -> int;
    virtual auto get_int_base() const -> int;

    virtual auto get_str_bonus() const -> int;
    virtual auto get_dex_bonus() const -> int;
    virtual auto get_per_bonus() const -> int;
    virtual auto get_int_bonus() const -> int;

    auto get_speed() const -> int override;

    // Penalty modifiers applied for ranged attacks due to low stats
    virtual auto ranged_dex_mod() const -> int;
    virtual auto ranged_per_mod() const -> int;

    /** Setters for stats exclusive to characters */
    virtual void set_str_bonus(int nstr);
    virtual void set_dex_bonus(int ndex);
    virtual void set_per_bonus(int nper);
    virtual void set_int_bonus(int nint);
    virtual void mod_str_bonus(int nstr);
    virtual void mod_dex_bonus(int ndex);
    virtual void mod_per_bonus(int nper);
    virtual void mod_int_bonus(int nint);
    void mod_str_bonus(int nstr, bool force_on_tick);
    void mod_dex_bonus(int ndex, bool force_on_tick);
    void mod_per_bonus(int nper, bool force_on_tick);
    void mod_int_bonus(int nint, bool force_on_tick);

    // Prints message(s) about current health
    void print_health() const;

    /** Getters for health values exclusive to characters */
    virtual auto get_healthy() const -> float;
    virtual auto get_healthy_mod() const -> float;

    /** Modifiers for health values exclusive to characters */
    virtual void mod_healthy(float nhealthy);
    virtual void mod_healthy_mod(float nhealthy_mod, float cap);

    /** Setters for health values exclusive to characters */
    virtual void set_healthy(float nhealthy);
    virtual void set_healthy_mod(float nhealthy_mod);

    /** Getter for need values exclusive to characters */
    auto get_stored_kcal() const -> int;
    // Maximum stored calories, excluding stomach.
    // If more would be digested, it is instead wasted.
    auto max_stored_kcal() const -> int;
    auto get_kcal_percent() const -> float;
    auto get_thirst() const -> int;
    auto get_thirst_description() const -> std::pair<std::string, nc_color>;
    auto get_hunger_description() const -> std::pair<std::string, nc_color>;
    auto get_fatigue_description() const -> std::pair<std::string, nc_color>;
    auto get_fatigue() const -> int;
    auto get_sleep_deprivation() const -> int;

    auto get_pain_description() const -> std::pair<std::string, nc_color> override;

    /** Modifiers for need values exclusive to characters */
    virtual void mod_stored_kcal(int nkcal);
    virtual void mod_stored_nutr(int nnutr);
    virtual void mod_thirst(int nthirst);
    virtual void mod_fatigue(int nfatigue);
    virtual void mod_sleep_deprivation(int nsleep_deprivation);

    /** Setters for need values exclusive to characters */
    virtual void set_stored_kcal(int kcal);
    virtual void set_thirst(int nthirst);
    virtual void set_fatigue(int nfatigue);
    virtual void set_sleep_deprivation(int nsleep_deprivation);

    void mod_stat(const std::string& stat, float modifier) override;

    /** Get size class of character **/
    auto get_size() const -> creature_size override;
    /** Recalculate size class of character **/
    void recalculate_size();

    /** Calculates the various speed bonuses we will get from mutations, etc. */
    void recalc_speed_bonus();

    /** Returns either "you" or the player's name. capitalize_first assumes
        that the character's name is already upper case and uses it only for
        possessive "your" and "you"
    **/
    auto disp_name(bool possessive = false, bool capitalize_first = false) const
        -> std::string override;
    /** Returns the name of the player's outer layer, e.g. "armor plates" */
    auto skin_name() const -> std::string override;

    /* returns the character's faction */
    virtual auto get_faction() const -> faction* { return nullptr; }
    void set_fac_id(const std::string& my_fac_id);

    /** Combat getters */
    auto get_dodge_base() const -> float override;
    auto get_hit_base() const -> float override;
    auto get_dodge() const -> float override;
    auto dodge_roll() -> float override;
    auto get_melee() const -> float override;

    auto bub_pos() const -> tripoint_bub_ms override;
    auto abs_pos() const -> tripoint_abs_ms override;
    /** Returns the player's sight range */
    auto sight_range(int light_level) const -> int override;
    /** Returns the range at which the player can spot camouflaged creatures */
    auto spotting_range() const -> int override;
    /** Returns the player maximum vision range factoring in mutations, diseases, and other effects
     */
    auto unimpaired_range() const -> int;
    /** Returns true if overmap tile is within player line-of-sight */
    auto overmap_los(const tripoint_abs_omt& omt, int sight_points) -> bool;
    /** Returns the distance the player can see on the overmap */
    auto overmap_sight_range(int light_level) const -> int;
    /** Returns the distance the player can see through walls */
    auto clairvoyance() const -> int;
    /** Returns true if the player has some form of impaired sight */
    auto sight_impaired() const -> bool;
    /** Returns true if the player or their vehicle has an alarm clock */
    auto has_alarm_clock() const -> bool;
    /** Returns true if the player or their vehicle has a watch */
    auto has_watch() const -> bool;
    /** Returns true if the player is knocked over or has broken legs */
    auto is_on_ground() const -> bool override;
    /** Returns the player's speed for swimming across water tiles */
    auto swim_speed() const -> int;
    /**
     * Adds a reason for why the player would miss a melee attack.
     *
     * To possibly be messaged to the player when he misses a melee attack.
     * @param reason A message for the player that gives a reason for him missing.
     * @param weight The weight used when choosing what reason to pick when the
     * player misses.
     */
    void add_miss_reason(const std::string& reason, unsigned int weight);
    /** Clears the list of reasons for why the player would miss a melee attack. */
    void clear_miss_reasons();
    /**
     * Returns an explanation for why the player would miss a melee attack.
     */
    auto get_miss_reason() -> std::string;
    /** Knocks the character to a specified tile */
    void knock_back_to(const tripoint_bub_ms& to) override;
    /** Returns multiplier on fall damage at low velocity (knockback/pit/1 z-level, not 5 z-levels)
     */
    auto fall_damage_mod() const -> float override;
    /** Deals falling/collision damage with terrain/creature at pos */
    auto impact(int force, const tripoint_bub_ms& pos) -> int override;
    /** Returns overall % of HP remaining */
    auto hp_percentage() const -> int override;

    /**
     * Handles passive regeneration of pain and maybe hp.
     */
    void regen(int rate_multiplier);
    // called once per 24 hours to enforce the minimum of 1 hp healed per day
    // TODO: Move to Character once heal() is moved
    void enforce_minimum_healing();
    /** get best quality item that this character has */
    auto best_quality_item(const quality_id& qual) -> item*;
    /** Handles health fluctuations over time */
    virtual void update_health(int external_modifiers = 0);
    /** Updates all "biology" by one turn. Should be called once every turn. */
    void update_body();
    /// Updates all "biology" as if @p duration passed. Without @p regen_stamina, stamina
    /// stays as it is.
    void update_body(const time_duration& duration, bool regen_stamina = true);
    /** Updates the stomach to give accurate hunger messages */
    void update_stomach(const time_duration& duration);
    /** Increases hunger, thirst, fatigue and stimulants wearing off. `rate_multiplier` is for
     * retroactive updates. */
    void update_needs(int rate_multiplier);
    auto calc_needs_rates() const -> needs_rates;
    /** Kills the player if too hungry, stimmed up etc., forces tired player to sleep and prints
     * warnings. */
    void check_needs_extremes();
    /** Returns if the player has hibernation mutation and is asleep and well fed */
    auto is_hibernating() const -> bool;
    /** Maintains body temperature */
    void update_bodytemp(const map& m, const weather_manager& weather);

    /** Getters/setters for body part temperature.
     *  This could go under Creature, but Character is the class with update_bodytemp. */
    auto get_part_temp_cur(const bodypart_id& id) const -> units::temperature;
    auto set_part_temp_cur(const bodypart_id& id, units::temperature temp) -> void;
    auto get_temp_cur() -> std::map<bodypart_id, units::temperature>;
    auto set_temp_cur(units::temperature temp) -> void;

    /** Define blood loss (in percents) */
    auto blood_loss(const bodypart_id& bp) const -> int;

    /** Resets the value of all bonus fields to 0. */
    void reset_bonuses() override;
    /** Resets stats, and applies effects in an idempotent manner */
    void reset_stats() override;
    /** Handles stat and bonus reset. */
    void reset() override;

    void environmental_revert_effect();

    /** Recalculates encumbrance cache. */
    void reset_encumbrance();
    /** Returns ENC provided by armor, etc. */
    auto encumb(const bodypart_str_id& bp) const -> int;

    /** Returns body weight plus weight of inventory and worn/wielded items */
    auto get_weight() const -> units::mass override;
    /** Get encumbrance for all body parts. */
    auto get_encumbrance() const -> char_encumbrance_data;
    /** Get encumbrance for all body parts as if `new_item` was also worn. */
    auto get_encumbrance(const item& new_item) const -> char_encumbrance_data;
    /** Get encumbrance penalty per layer & body part */
    auto extra_encumbrance(layer_level level, const bodypart_str_id& bp) const -> int;

    /** Returns true if the character is wearing power armor */
    auto is_wearing_power_armor(bool* hasHelmet = nullptr) const -> bool;
    /** Returns true if the character is wearing active power */
    auto is_wearing_active_power_armor() const -> bool;
    /** Returns true if the player is wearing an active optical cloak */
    auto is_wearing_active_optcloak() const -> bool;

    /** Returns true if the player is in a climate controlled area or armor */
    auto in_climate_control() -> bool;

    /** Returns true if the player isn't able to see */
    auto is_blind() const -> bool;

    auto is_invisible() const -> bool;
    /** Checks is_invisible() as well as other factors */
    auto visibility(bool check_color = false, int stillness = 0) const -> int;

    /** Returns character luminosity based on the brightest active item they are carrying */
    auto active_light() const -> float;

    auto sees_with_specials(const Creature& critter, const bool force_path = false) const
        -> enchantment_vision_id;

    /** Bitset of all the body parts covered only with items with `flag` (or nothing) */
    auto exclusive_flag_coverage(const flag_id& flag) const -> body_part_set;

    /** Processes effects which may prevent the Character from moving (bear traps, crushed, etc.).
     *  Returns false if movement is stopped. */
    auto move_effects(bool attacking) -> bool override;
    auto move_effects(bool attacking, bool skip_pit_escape) -> bool;

    void wait_effects();

    /** Check against the character's current movement mode */
    auto movement_mode_is(character_movemode mode) const -> bool;
    auto get_movement_mode() const -> character_movemode;

    virtual void set_movement_mode(character_movemode mode) = 0;
    void force_movement_mode(character_movemode mode);

    /**Determine if character is susceptible to dis_type and if so apply the symptoms*/
    void expose_to_disease(diseasetype_id dis_type);
    /**
     * Handles end-of-turn processing.
     */
    void process_turn() override;
    auto action_move_factor() const -> int override;
    /** Processes human-specific effects of effects before calling Creature::process_effects(). */
    void process_effects_internal() override;
    /** Handles the still hard-coded effects. */
    void hardcoded_effects(effect& it);
    /** Processes human-specific effects of an effect. */
    void process_one_effect(effect& it, bool is_new) override;
    /** Process active items */
    void process_items(int turns = 1);

    /** Recalculates HP after a change to max strength */
    void recalc_hp();
    /** Sets hp for all body parts */
    void calc_all_parts_hp(float hp_mod = 0.0, float hp_adjust = 0.0, int str_max = 0);
    /** Modifies the player's sight values
     *  Must be called when any of the following change:
     *  This must be called when any of the following change:
     * - effects
     * - bionics
     * - traits
     * - underwater
     * - clothes
     */
    void recalc_sight_limits();
    /**
     * Returns the apparent light level at which the player can see.
     * This is adjusted by the light level at the *character's* position
     * to simulate glare, etc, night vision only works if you are in the dark.
     */
    auto get_vision_threshold(float light_level) const -> float;
    /**
     * Returns the vision range of night vision
     */
    auto night_vision_sight_range() const -> float;
    /**
     * Flag encumbrance for updating.
     */
    void flag_encumbrance();
    /**
     * Checks worn items for the "RESET_ENCUMBRANCE" flag, which indicates
     * that encumbrance may have changed and require recalculating.
     */
    void check_item_encumbrance_flag();

    /** Returns true if the character is wearing something on the entered bodypart_id, ignoring
     * items with the ALLOWS_NATURAL_ATTACKS flag */
    auto natural_attack_restricted_on(const bodypart_id& bp) const -> bool;

    int blocks_left = 0;
    int dodges_left = 0;

    double recoil = MAX_RECOIL;

    profession_id prof;
    std::string custom_profession;

    /** Returns true if the player is able to use a grab breaking technique */
    auto can_use_grab_break_tec(const item& weap) const -> bool;
    /** Returns true if the player is able to use a miss recovery technique */
    auto can_miss_recovery(const item& weap) const -> bool;
    /** Returns true if the player has quiet melee attacks */
    auto is_quiet() const -> bool;
    /** Returns true if the player has stealthy movement */
    auto is_stealthy() const -> bool;

    auto uncanny_dodge() -> bool override;

    auto get_block_amount(const item& shield, const damage_unit& unit) -> float;
    /** Checks for chance that a ranged attack will hit other armor along the way */
    auto block_ranged_hit(Creature* source, bodypart_id& bp_hit, damage_instance& dam)
        -> bool override;

    // melee.cpp
    /** Checks for valid block abilities and reduces damage accordingly. Returns true if the player
     * blocks */
    auto block_hit(Creature* source, bodypart_id& bp_hit, damage_instance& dam) -> bool override;
    /** Returns the best item for blocking with */
    auto best_shield() -> item&;
    /** Calculates melee weapon wear-and-tear through use, returns true if item is destroyed. */
    auto handle_melee_wear(item& shield, float wear_multiplier = 1.0f) -> bool;
    /** Returns a random valid technique */
    auto pick_technique(
        Creature& t, const item& weap, bool crit, bool dodge_counter, bool block_counter)
        -> matec_id;
    struct technique_query_options {
        Creature& target;
        const item& weapon;
        bool critical_hit = false;
        bool dodge_counter = false;
        bool block_counter = false;
        bool use_weighting = true;
        bool allow_counter_techniques = false;
        bool allow_defensive_techniques = false;
    };
    /** Returns all valid techniques for the current combat context */
    auto get_valid_techniques(const technique_query_options& options) -> std::vector<matec_id>;
    void perform_technique(
        const ma_technique& technique, Creature& t, damage_instance& di, int& move_cost);

    /** Broken out of below function for the purpose of using it in other places, namely item info
     * displays */
    auto get_melee_stamina_cost(const item& weapon) -> int;
    /**
     * Sets up a melee attack and handles melee attack function calls
     * @param t Creature to attack
     * @param allow_special whether non-forced martial art technique or mutation attack should be
     *   possible with this attack.
     * @param force_technique special technique to use in attack (leave as nullptr to use random
     * technique).
     * @param allow_unarmed always uses the wielded weapon regardless of martialarts style
     */
    void melee_attack(
        Creature& t, bool allow_special, const matec_id* force_technique = nullptr,
        bool allow_unarmed = true);

    /** Handles combat effects, returns a string of any valid combat effect messages */
    auto melee_special_effects(Creature& t, damage_instance& d, item& weap) -> std::string;
    /** Performs special attacks and their effects (poisonous, stinger, etc.) */
    void perform_special_attacks(Creature& t, dealt_damage_instance& dealt_dam);

    /** Handles reach melee attack on point p */
    void reach_attack(const tripoint_bub_ms& p);
    // HACK for mdefense::zapback
    bool reach_attacking = false;

    /** Returns value of player's stable footing */
    auto stability_roll() const -> float override;

    /** Returns a vector of valid mutation attacks */
    auto mutation_attacks(Creature& t) const -> std::vector<special_attack>;
    /** Returns the bonus bashing damage the player deals based on their stats */
    auto bonus_damage(bool random) const -> float;
    /** Everything up to, but excluding, final roll of @ref hit_roll */
    auto get_melee_hit(const item& weapon, const attack_statblock& attack) const -> float;
    /** Returns the player's basic hit roll that is compared to the target's dodge roll */
    auto hit_roll(const item& weapon, const attack_statblock& attack) const -> float;
    /** Returns the chance to critical given a hit roll and target's dodge roll */
    auto crit_chance(
        float roll_hit, float target_dodge, const item& weap, const attack_statblock& attack) const
        -> double;
    /** Returns true if the player scores a critical hit */
    auto scored_crit(float target_dodge, const item& weap, const attack_statblock& attack) const
        -> bool;
    /** Returns cost (in moves) of attacking with given item (no modifiers, like stuck) */
    auto attack_cost(const item& weap) const -> int;
    /** Gets melee accuracy component from weapon+skills */
    auto get_hit_weapon(const item& weap, const attack_statblock& attack) const -> float;

private:
    /** Check if an area-of-effect technique has valid targets */
    auto valid_aoe_technique(Creature& t, const ma_technique& technique) -> bool;
    auto valid_aoe_technique(
        Creature& t, const ma_technique& technique, std::vector<Creature*>& targets) -> bool;

public:
    void on_dodge(Creature* source, int difficulty) override;
    void on_hit(Creature* source, bodypart_id bp_hit, dealt_projectile_attack const* proj) override;
    /** Handles special effects when the Character hits a Creature */
    void did_hit(Creature& target);

    /** Actually hurt the player, hurts a body_part directly, no armor reduction */
    void apply_damage(
        Creature* source, item* source_weapon, item* source_projectile, bodypart_id hurt, int dam,
        bool bypass_med = false) override;
    void apply_damage(
        Creature* source, item* source_weapon, bodypart_id hurt, int dam,
        bool bypass_med = false) override;
    void apply_damage(
        Creature* source, bodypart_id hurt, int dam, bool bypass_med = false) override;
    /** Calls Creature::deal_damage and handles damaged effects (waking up, etc.) */
    auto deal_damage(
        Creature* source, bodypart_id bp, const damage_instance& d, item* source_weapon,
        item* source_projectile) -> dealt_damage_instance override;
    auto deal_damage(
        Creature* source, bodypart_id bp, const damage_instance& d, item* source_weapon)
        -> dealt_damage_instance override;
    auto deal_damage(Creature* source, bodypart_id bp, const damage_instance& d)
        -> dealt_damage_instance override;
    /** Reduce healing effect intensity, return initial intensity of the effect */
    auto reduce_healing_effect(const efftype_id& eff_id, int remove_med, const bodypart_id& hurt)
        -> int;

    void cough(bool harmful = false, int loudness = 4);
    /**
     * Check for relevant passive, non-clothing that can absorb damage, and reduce by specified
     * damage unit.  Only flat bonuses are checked here.  Multiplicative ones are checked in
     * @ref player::absorb_hit.  The damage amount will never be reduced to less than 0.
     * This is called from @ref player::absorb_hit
     */
    void passive_absorb_hit(const bodypart_id& bp, damage_unit& du) const;
    /** Runs through all bionics and armor on a part and reduces damage through their armor_absorb
     */
    void absorb_hit(const bodypart_id& bp, damage_instance& dam) override;
    /**
     * Reduces and mutates du, prints messages about armor taking damage.
     * @return true if the armor was completely destroyed (and the item must be deleted).
     */
    auto armor_absorb(damage_unit& du, item& armor, const bodypart_id& bp) -> bool;
    /**
     * Check for passive bionics that provide armor, and returns the armor bonus
     * This is called from player::passive_absorb_hit
     */
    auto bionic_armor_bonus(const bodypart_id& bp, damage_type dt) const -> float;
    /** Returns the armor bonus against given type from martial arts buffs */
    auto mabuff_armor_bonus(damage_type type) const -> int;
    /** Returns overall fire resistance */
    auto get_armor_fire(const std::map<bodypart_id, std::vector<const item*>>& clothing_map) const
        -> std::map<bodypart_id, int>;
    // --------------- Mutation Stuff ---------------
    /** Returns the id of a random trait matching the given predicate */
    auto get_random_trait(const std::function<bool(const mutation_branch&)>& func) -> trait_id;
    void randomize_cosmetic_trait(std::string mutation_type);
    /** Returns true if character has a conflicting trait to the entered trait. */
    void clear_cosmetic_traits(std::string mutation_type, trait_id trait);

    // In mutation.cpp
    /** Returns true if the player has the entered trait */
    auto has_trait(const trait_id& b) const -> bool override;

    /** Returns true if the player has one of the traits from set */
    auto has_one_of_traits(const TraitSet& trait_set) const -> bool;

    /** Returns true if the player has the entered starting trait */
    auto has_base_trait(const trait_id& b) const -> bool;
    /** Returns true if player has a trait with a flag */
    auto has_trait_flag(const trait_flag_str_id& b) const -> bool;

    auto has_trait_type(const std::string& mut_type) const -> bool;

    /** Returns true if character has a trait which cancels the entered trait. */
    auto has_opposite_trait(const trait_id& flag) const -> bool;

    /** Toggles a trait on the player and in their mutation list */
    void toggle_trait(const trait_id&);
    /** Toggles a bionic on the player */
    void toggle_bionic(const bionic_id&);
    /** Add or removes a mutation on the player, but does not trigger mutation loss/gain effects. */
    void set_mutation(const trait_id&);
    void unset_mutation(const trait_id&);
    /**Unset switched mutation and set target mutation instead*/
    void switch_mutations(const trait_id& switched, const trait_id& target, bool start_powered);

    // Trigger and disable mutations that can be so toggled.
    void activate_mutation(const trait_id& mutation);
    void deactivate_mutation(const trait_id& mut);

    /** Removes the appropriate costs (NOTE: will reapply mods & recalc sightlines in case of newly
     * activated mutation). */
    void mutation_spend_resources(const trait_id& mut);

    /** Converts a bodypart_str_id to its main part */
    static auto bp_to_hp(const bodypart_str_id& bp) -> bodypart_str_id;

    auto can_mount(const monster& critter) const -> bool;
    auto get_mountable_status(const monster& critter) const -> mountable_status;
    void mount_creature(monster& z);
    auto is_mounted() const -> bool;
    auto check_mount_will_move(const tripoint_bub_ms& dest_loc) -> bool;
    auto check_mount_is_spooked() -> bool;
    void dismount();
    void forced_dismount();

    auto is_deaf() const -> bool;
    /** Returns true if the player has two functioning arms */
    auto has_two_arms() const -> bool;
    /** Returns the number of functioning arms */
    auto get_working_arm_count() const -> int;
    /** Returns the number of functioning legs */
    auto get_working_leg_count() const -> int;
    /** Returns true if the limb is disabled (12.5% or less hp, or broken)*/
    auto is_limb_disabled(const bodypart_id& limb) const -> bool;
    /** Returns true if the limb is broken */
    auto is_limb_broken(const bodypart_id& limb) const -> bool;
    /** source of truth of whether a Character can run */
    auto can_run() -> bool;
    /** source of truth of whether a Character can run */
    void try_remove_downed(Character& c);
    /** Hurts all body parts for dam, no armor reduction */
    void hurtall(int dam, Creature* source, bool disturb = true);
    /** Harms all body parts for dam, with armor reduction. If vary > 0 damage to parts are random
     * within vary % (1-100) */
    auto hitall(int dam, int vary, Creature* source) -> int;
    /** Handles effects that happen when the player is damaged and aware of the fact. */
    void on_hurt(Creature* source, bool disturb = true);
    /** Heals a bodypart_id for dam */
    void heal(const bodypart_id& healed, int dam);
    /** Heals all body parts for dam */
    void healall(int dam);
    /**
     * Displays menu with body part hp, optionally with hp estimation after healing.
     * Returns selected part.
     * menu_header - name of item that triggers this menu
     * show_all - show and enable choice of all limbs, not only healable
     * precise - show numerical hp
     * normal_bonus - heal normal limb
     * head_bonus - heal head
     * torso_bonus - heal torso
     * bleed - chance to stop bleeding
     * bite - chance to remove bite
     * infect - chance to remove infection
     * bandage_power - quality of bandage
     * disinfectant_power - quality of disinfectant
     */
    auto body_window(
        const std::string& menu_header, bool show_all, bool precise, int normal_bonus,
        int head_bonus, int torso_bonus, float bleed, float bite, float infect, float bandage_power,
        float disinfectant_power) const -> bodypart_str_id;

    // Returns color which this limb would have in healing menus
    auto limb_color(const bodypart_str_id& bp, bool bleed, bool bite, bool infect) const
        -> nc_color;

    static const std::vector<material_id> fleshy;
    auto made_of(const material_id& m) const -> bool override;
    auto made_of_any(const std::set<material_id>& ms) const -> bool override;

    void setpos(const tripoint_bub_ms& p) override;
    void setpos(const tripoint_abs_ms& p) override;
    /**
     * Returns the location of the player in global submap coordinates.
     */
    auto abs_sm_pos() const -> tripoint_abs_sm;
    /**
     * Returns the location of the player in global overmap terrain coordinates.
     */
    auto abs_omt_pos() const -> tripoint_abs_omt;

private:
    /** Retrieves a stat mod of a mutation. */
    auto get_mod(const trait_id& mut, const std::string& arg) const -> int;
    /** Applies skill-based boosts to stats **/
    void apply_skill_boost();

protected:
    void do_skill_rust(const time_duration& duration);
    /** Applies stat mods to character. */
    void apply_mods(const trait_id& mut, bool add_remove);

    /** Recalculate encumbrance for all body parts. */
    auto calc_encumbrance() const -> char_encumbrance_data;
    /** Recalculate encumbrance for all body parts as if `new_item` was also worn. */
    auto calc_encumbrance(const item& new_item) const -> char_encumbrance_data;

    /** Applies encumbrance from mutations and bionics only */
    void mut_cbm_encumb(char_encumbrance_data& vals) const;

    /** Return the position in the worn list where new_item would be
     * put by default */
    auto position_to_wear_new_item(const item& new_item) -> location_vector<item>::iterator;

    /** Applies encumbrance from items only
     * If new_item is not null, then calculate under the asumption that it
     * is added to existing work items. */
    void item_encumb(char_encumbrance_data& vals, const item& new_item) const;

public:
    // recalculates enchantment cache by iterating through all held, worn, and wielded items
    void recalculate_enchantment_cache();
    void rebuild_mutation_cache();

    /**
     * Checks weather we have an enchantment flag
     */
    auto has_enchantment_flag(enchantment_flag_id value) const -> bool;
    /**
     * Calculate bonus from enchantments for given base value.
     */
    auto bonus_from_enchantments(double base, enchantment_value_id value, bool round = false) const
        -> double;

    /** Returns true if the player has an enchantment with that fake item */
    auto has_enchantment_with_fake(const itype_id& it) const -> bool;

    /** Returns all fake items from currently active enchantments */
    auto get_enchantment_fake_items() const -> std::set<itype_id>;

    /** Returns true if the player has any martial arts buffs attached */
    auto has_mabuff(const mabuff_id& buff_id) const -> bool;
    /** Returns true if the player has a grab breaking technique available */
    auto has_grab_break_tec() const -> bool override;

    /** Returns the to hit bonus from martial arts buffs */
    auto mabuff_tohit_bonus() const -> float;
    /** Returns the dodge bonus from martial arts buffs */
    auto mabuff_dodge_bonus() const -> float;
    /** Returns the block bonus from martial arts buffs */
    auto mabuff_block_bonus() const -> int;
    /** Returns the speed bonus from martial arts buffs */
    auto mabuff_speed_bonus() const -> int;
    /** Returns the arpen bonus from martial arts buffs*/
    auto mabuff_arpen_bonus(damage_type type) const -> int;
    /** Returns the target armor multiplier from martial arts buffs */
    auto mabuff_tg_armor_mult(damage_type type) const -> float;
    /** Returns the damage multiplier to given type from martial arts buffs */
    auto mabuff_damage_mult(damage_type type) const -> float;
    /** Returns the flat damage bonus to given type from martial arts buffs, applied after the
     * multiplier */
    auto mabuff_damage_bonus(damage_type type) const -> int;
    /** Returns the flat penalty to move cost of attacks. If negative, that's a bonus. Applied after
     * multiplier. */
    auto mabuff_attack_cost_penalty() const -> int;
    /** Returns the multiplier on move cost of attacks. */
    auto mabuff_attack_cost_mult() const -> float;

    /** Handles things like removal of armor, etc. */
    void mutation_effect(const trait_id& mut);
    /** Handles what happens when you lose a mutation. */
    void mutation_loss_effect(const trait_id& mut);

    auto has_active_mutation(const trait_id& b) const -> bool;

private:
    // The old mutation algorithm
    void old_mutate();

public:
    /** Picks a random valid mutation and gives it to the Character, possibly removing/changing
     * others along the way */
    void mutate();
    /** Returns true if the player doesn't have the mutation or a conflicting one and it complies
     * with the force typing */
    auto mutation_ok(const trait_id& mutation, bool force_good, bool force_bad) const -> bool;
    /** Picks a random valid mutation in a category and mutate_towards() it */
    void mutate_category(const mutation_category_id& cat);
    /** Picks a random valid mutation in a category, mutate_towards() it and possibly cross thresh
     */
    void mutate_category(const mutation_category_id& cat, bool cross_thresh);
    /** Mutates toward one of the given mutations, upgrading or removing conflicts if necessary */
    auto mutate_towards(std::vector<trait_id> muts, int num_tries = INT_MAX) -> bool;
    /** Mutates toward the entered mutation, upgrading or removing conflicts if necessary */
    auto mutate_towards(const trait_id& mut) -> bool;
    /** Removes a mutation, downgrading to the previous level if possible */
    void remove_mutation(const trait_id& mut, bool silent = false);
    /** Calculate percentage chances for mutations */
    auto mutation_chances() const -> std::map<trait_id, float>;
    /** Returns true if the player has the entered mutation child flag */
    auto has_child_flag(const trait_id& flag) const -> bool;
    /** Removes the mutation's child flag from the player's list */
    void remove_child_flag(const trait_id& flag);
    /** Recalculates mutation_category_level[] values for the player */
    void set_highest_cat_level();
    /** Returns the highest mutation category */
    auto get_highest_category() const -> mutation_category_id;
    /** Recalculates mutation drench protection for all bodyparts (ignored/good/neutral stats) */
    void drench_mut_calc();
    /** Recursively traverses the mutation's prerequisites and replacements, building up a map */
    void build_mut_dependency_map(
        const trait_id& mut, std::unordered_map<trait_id, int>& dependency_map, int distance);

    /**
     * Returns true if this category of mutation is allowed.
     */
    auto is_category_allowed(const std::vector<mutation_category_id>& category) const -> bool;
    auto is_category_allowed(const mutation_category_id& category) const -> bool;

    auto is_weak_to_water() const -> bool;

    /**Check for mutation disallowing the use of an healing item*/
    auto can_use_heal_item(const item& med) const -> bool;

    auto can_install_cbm_on_bp(const std::vector<bodypart_id>& bps) const -> bool;

    /**
     * Returns resistances on a body part provided by mutations
     */
    // TODO: Cache this, it's kinda expensive to compute
    auto mutation_armor(bodypart_id bp) const -> resistances;
    auto mutation_armor(bodypart_id bp, damage_type dt) const -> float;
    auto mutation_armor(bodypart_id bp, const damage_unit& du) const -> float;

    // --------------- Bionic Stuff ---------------
    /** Handles bionic activation effects of the entered bionic, returns if anything activated */
    auto activate_bionic(bionic& bio, bool eff_only = false, bool* close_bionics_ui = nullptr)
        -> bool;
    auto get_bionics() const -> std::vector<bionic_id>;
    auto get_bionic_collection() const -> bionic_collection&;
    /** Get state of bionic with given id */
    auto get_bionic_state(const bionic_id& id) -> bionic&;
    /** Returns amount of Storage CBMs in the corpse **/
    auto amount_of_storage_bionics() const -> std::pair<int, int>;
    /** Returns true if the player has the entered bionic id */
    auto has_bionic(const bionic_id& b) const -> bool;
    /** Returns true if the player has the entered bionic id and it is powered on */
    auto has_active_bionic(const bionic_id& b) const -> bool;
    /** Returns true if the player has any bionic that generates power indefinitely
     *  (perpetual-fueled passive generator or metabolic power source). */
    auto has_indefinite_power_source() const -> bool;
    /** Returns true if the player has a bionic with that fake item and it is powered on */
    auto has_active_bionic_with_fake(const itype_id& it) const -> bool;
    /** Returns the number of bionics of a certain type the player has */
    auto count_bionic_of_type(const bionic_id& bio) const -> int;
    /**Returns true if the player has any bionic*/
    auto has_any_bionic() const -> bool;
    /**Returns true if the character can fuel a bionic with the item*/
    auto can_fuel_bionic_with(const item& it) const -> bool;
    /**Return bionic_id of bionics able to use it as fuel*/
    auto get_bionic_fueled_with(const item& it) const -> std::vector<bionic_id>;
    /**Return bionic_id of fueled bionics*/
    auto get_fueled_bionics() const -> std::vector<bionic_id>;
    /**Returns bionic_id of first remote fueled bionic found*/
    auto get_remote_fueled_bionic() const -> bionic_id;
    /**Return bionic_id of bionic of most fuel efficient bionic*/
    auto get_most_efficient_bionic(const std::vector<bionic_id>& bids) const -> bionic_id;
    /**Return list of available fuel for this bionic*/
    auto get_fuel_available(const bionic_id& bio) const -> std::vector<itype_id>;
    /**Return available space to store specified fuel*/
    auto get_fuel_type_available(const itype_id& fuel) const -> int;
    /**Return available space to store specified fuel*/
    auto get_fuel_capacity(const itype_id& fuel) const -> int;
    /**Return total space to store specified fuel*/
    auto get_total_fuel_capacity(const itype_id& fuel) const -> int;
    /**Updates which bionic contain fuel and which is empty*/
    void update_fuel_storage(const itype_id& fuel);
    /**Get stat bonus from bionic*/
    auto get_mod_stat_from_bionic(const character_stat& Stat) const -> int;
    /** Handles bionic effects over time of the entered bionic */
    void process_bionic(bionic& bio);
    /** Handles bionic deactivation effects of the entered bionic, returns if anything
     *  deactivated */
    auto deactivate_bionic(bionic& bio, bool eff_only = false) -> bool;
    /** Whether character has any bionics installed */
    auto has_bionics() const -> bool;
    /** Remove all bionics */
    void clear_bionics();
    auto get_used_bionics_slots(const bodypart_id& bp) const -> int;
    auto get_total_bionics_slots(const bodypart_id& bp) const -> int;
    auto get_free_bionics_slots(const bodypart_id& bp) const -> int;

    /** Handles process of introducing patient into anesthesia during Autodoc operations. Requires
     * anesthesia kits or NOPAIN mutation */
    void introduce_into_anesthesia(
        const time_duration& duration, Character& installer, bool needs_anesthesia);
    /** Removes a bionic from my_bionics[] */
    void remove_bionic(const bionic_id& b);
    /** Adds a bionic to my_bionics[] */
    void add_bionic(const bionic_id& b);
    /**Calculate skill bonus from tiles in radius*/
    auto env_surgery_bonus(int radius) -> float;
    /** Calculate skill for (un)installing bionics */
    auto bionics_adjusted_skill(
        const skill_id& most_important_skill, const skill_id& important_skill,
        const skill_id& least_important_skill, int skill_level = -1) -> float;
    /** Calculate non adjusted skill for (un)installing bionics */
    auto bionics_pl_skill(
        const skill_id& most_important_skill, const skill_id& important_skill,
        const skill_id& least_important_skill, int skill_level = -1) -> int;
    /**Is the installation possible*/
    auto can_install_bionics(
        const itype& type, Character& installer, bool autodoc = false, int skill_level = -1)
        -> bool;
    auto bionic_installation_issues(const bionic_id& bioid) const -> std::map<bodypart_id, int>;
    /** Initialize all the values needed to start the operation player_activity */
    auto install_bionics(
        const itype& type, Character& installer, bool autodoc = false, int skill_level = -1)
        -> bool;
    /**Success or failure of installation happens here*/
    void perform_install(
        bionic_id bid, bionic_id upbid, int difficulty, int success, int pl_skill,
        const std::string& installer_name, const std::vector<trait_id>& trait_to_rem);
    void do_damage_for_bionic_failure(int min_damage, int max_damage);
    void bionics_install_failure(
        const std::string& installer, int difficulty, int success, float adjusted_skill);

    /**Is The uninstallation possible*/
    auto can_uninstall_bionic(
        const bionic_id& b_id, Character& installer, bool autodoc = false, int skill_level = -1)
        -> bool;
    /** Initialize all the values needed to start the operation player_activity */
    auto uninstall_bionic(
        const bionic_id& b_id, Character& installer, bool autodoc = false, int skill_level = -1)
        -> bool;
    /**Succes or failure of removal happens here*/
    void perform_uninstall(bionic_id bid, int difficulty, int success, int pl_skill);
    /**When a player fails the surgery*/
    void bionics_uninstall_failure(int difficulty, int success, float adjusted_skill);

    /**Used by monster to perform surgery*/
    auto uninstall_bionic(
        const bionic& target_cbm, monster& installer, Character& patient, float adjusted_skill)
        -> bool;
    /**When a monster fails the surgery*/
    void bionics_uninstall_failure(
        monster& installer, Character& patient, int difficulty, int success, float adjusted_skill);

    /**Convert fuel to bionic power*/
    auto burn_fuel(bionic& bio, bool start = false) -> bool;
    /**Passively produce power from PERPETUAL fuel*/
    void passive_power_gen(bionic& bio);
    /**Find fuel used by remote powered bionic*/
    auto find_remote_fuel(bool look_only = false) -> itype_id;
    /**Consume fuel used by remote powered bionic, return amount of request unfulfilled (0 if
     * totally successful).*/
    auto consume_remote_fuel(units::energy amount) -> units::energy;
    void reset_remote_fuel();
    /**Handle heat from exothermic power generation*/
    void heat_emission(bionic& bio, int fuel_energy);
    /**Applies modifier to fuel_efficiency and returns the resulting efficiency*/
    auto get_effective_efficiency(bionic& bio, float fuel_efficiency) -> float;

    auto get_power_level() const -> units::energy;
    auto get_max_power_level() const -> units::energy;
    void mod_power_level(const units::energy& npower);
    void mod_max_power_level(const units::energy& npower_max);
    void set_power_level(const units::energy& npower);
    void set_max_power_level(const units::energy& npower_max);
    auto is_max_power() const -> bool;
    auto has_power() const -> bool;
    auto has_max_power() const -> bool;
    auto enough_power_for(const bionic_id& bid) const -> bool;
    void conduct_blood_analysis() const;
    // --------------- Generic Item Stuff ---------------

    struct has_mission_item_filter {
        int mission_id;
        auto operator()(detached_ptr<item>&& it) -> VisitResponse {
            if (it->mission_id == mission_id) { detached_ptr<item> destroyed = std::move(it); }
            return VisitResponse::NEXT;
        }
    };

    // -2 position is 0 worn index, -3 position is 1 worn index, etc
    static auto worn_position_to_index(int position) -> int { return -2 - position; }

    // checks to see if an item is worn
    auto is_worn(const item& thing) const -> bool {
        for (const auto& elem : worn) {
            if (&thing == elem) { return true; }
        }
        return false;
    }

    /**
     * Asks how to use the item (if it has more than one use_method) and uses it.
     * Returns true if it destroys the item. Consumes charges from the item.
     * Multi-use items are ONLY supported when all use_methods are iuse_actor!
     */
    virtual auto invoke_item(item*, const tripoint_bub_ms& pt) -> bool;
    /** As above, but with a pre-selected method. Debugmsg if this item doesn't have this method. */
    virtual auto invoke_item(item*, const std::string&, const tripoint_bub_ms& pt) -> bool;
    /** As above two, but with position equal to current position */
    virtual auto invoke_item(item*) -> bool;
    virtual auto invoke_item(item*, const std::string&) -> bool;

    /**
     * Drop, wear, stash or otherwise try to dispose of an item consuming appropriate moves
     * @param obj item to dispose of
     * @param prompt optional message to display in any menu
     * @return whether the item was successfully disposed of
     */
    virtual auto dispose_item(item& obj, const std::string& prompt = std::string()) -> bool;

    /** dispose_item for detached items. The item will be treated as if it's in the inventory and
     * returned if not handled. */
    auto dispose_item(detached_ptr<item>&& obj, const std::string& prompt = std::string())
        -> detached_ptr<item>;

    /**
     * Has the item enough charges to invoke its use function?
     * Also checks if UPS from this player is used instead of item charges.
     */
    auto has_enough_charges(const item& it, bool show_msg) const -> bool;

    /** Consume charges of a tool or comestible item, potentially destroying it in the process
     *  @param used item consuming the charges
     *  @param qty number of charges to consume which must be non-zero
     *  @return true if item was destroyed */
    auto consume_charges(item& used, int qty) -> bool;

    /**
     * Calculate (but do not deduct) the number of moves required when handling (e.g. storing,
     * drawing etc.) an item
     * @param it Item to calculate handling cost for
     * @param penalties Whether item volume and temporary effects (e.g. GRABBED, DOWNED) should be
     * considered.
     * @param base_cost Cost due to storage type.
     * @return cost in moves ranging from 0 to MAX_HANDLING_COST
     */
    auto item_handling_cost(
        const item& it, bool penalties = true, int base_cost = INVENTORY_HANDLING_PENALTY) const
        -> int;

    /**
     * Calculate (but do not deduct) the number of moves required when storing an item in a
     * container
     * @param it Item to calculate storage cost for
     * @param container Container to store item in
     * @param penalties Whether item volume and temporary effects (e.g. GRABBED, DOWNED) should be
     * considered.
     * @param base_cost Cost due to storage type.
     * @return cost in moves ranging from 0 to MAX_HANDLING_COST
     */
    auto item_store_cost(
        const item& it, const item& container, bool penalties = true,
        int base_cost = INVENTORY_HANDLING_PENALTY) const -> int;

    /** Calculate (but do not deduct) the number of moves required to wear an item */
    auto item_wear_cost(const item& it) const -> int;

    /** Returns the amount of item `type' that is currently worn */
    auto amount_worn(const itype_id& id) const -> int;

    /** Returns nearby items which match the provided predicate */
    auto nearby(const std::function<bool(item*, item*)>& func, int radius = 1)
        -> std::vector<item*>;

    /**
     * Similar to @ref remove_items_with, but considers only worn items and not their
     * content (@ref item::contents is not checked).
     * If the filter function returns a nullptr, the item is removed.
     */
    void remove_worn_items_with(
        const std::function<detached_ptr<item>(detached_ptr<item>&&)>& filter);

    /** Return the item pointer of the item with given invlet, return nullptr if
     * the player does not have such an item with that invlet. Don't use this on npcs.
     * Only use the invlet in the user interface, otherwise always use the item position. */
    auto invlet_to_item(int invlet) -> item*;

    // Returns the item with a given inventory position.
    auto i_at(int position) -> item&;
    auto i_at(int position) const -> const item&;
    /**
     * Returns the item position (suitable for @ref i_at or similar) of a
     * specific item. Returns INT_MIN if the item is not found.
     * Note that this may lose some information, for example the returned position is the
     * same when the given item points to the container and when it points to the item inside
     * the container. All items that are part of the same stack have the same item position.
     */
    auto get_item_position(const item* it) const -> int;

    auto inv_const_stack(int position) const -> const std::vector<item*>&;

    auto inv_const_slice() const -> const_invslice;

    void inv_assign_empty_invlet(item& it, bool force = false);

    auto inv_size() const -> size_t;

    void inv_restack();

    auto inv_remove_item(item*) -> detached_ptr<item>;

    void inv_unsort();

    void inv_clear();
    void dump_inv(std::vector<item*>& to);

    auto inv_assigned_invlet() -> std::map<char, itype_id>&;

    void inv_reassign_item(item& it, char invlet, bool remove_old = true);

    void inv_update_invlet(item& it);

    auto inv_position_by_item(item* it) const -> int;

    void inv_update_invlet_cache_with_item(item& it);

    auto inv_invlet_to_position(char invlet) const -> int;

    void rust_iron_items();

    void inv_set_stack_favorite(int position, bool favorite);

    auto inv_find_item(int position) const -> const item&;
    auto inv_find_item(int position) -> item&;

    auto inv_position_by_type(const itype_id& type) const -> int;

    /**
     * Returns all equipped items that require a limb to be held.
     */
    /*@{*/
    auto wielded_items() const -> std::vector<item*>;
    /*@}*/

    /**
     * Legacy code hack, don't use.
     * Returns the null item if martial art forces unarmed, otherwise @ref primary_weapon.
     * Use @ref wielded_items instead.
     */
    /*@{*/
    auto used_weapon() const -> item&;
    /*@}*/

    /**
     * Legacy code hack, don't use.
     * Returns the first wielded weapon or a null item.
     * Use @ref wielded_items instead.
     */
    /*@{*/
    auto primary_weapon() const -> item&;
    /*@}*/

    /**
     * Use this when primary weapon might not exist yet.
     * Returns the old primary weapon, if any.
     */
    auto set_primary_weapon(detached_ptr<item>&& new_weapon) -> detached_ptr<item>;

    /**
     * Try to find a container/s on character containing ammo of type it.typeId() and
     * add charges until the container is full.
     * @param unloading Do not try to add to a container when the item was intentionally unloaded.
     * @return Remaining charges which could not be stored in a container.
     */
    auto i_add_to_container(detached_ptr<item>&& it, bool unloading) -> detached_ptr<item>;
    auto i_add(detached_ptr<item>&& it, bool should_stack = true) -> item&;

    /**
     * Try to pour the given liquid into the given container/vehicle. The transferred charges are
     * removed from the liquid item. The return value is the remaining liquid that could not be
     * transferred. The functions do not consume any move points.
     * @return The remaining liquid, if any.
     */
    /**@{*/
    auto pour_into(item& container, detached_ptr<item>&& liquid, int limit = -1)
        -> detached_ptr<item>;
    auto pour_into(vehicle& veh, detached_ptr<item>&& liquid, int limit = -1) -> detached_ptr<item>;
    /**@}*/

    /**
     * Remove a specific item from player possession. The item is compared
     * by pointer. Contents of the item are removed as well.
     * @param pos The item position of the item to be removed. The item *must*
     * exists, use @ref has_item to check this.
     * @return A copy of the removed item.
     */
    auto i_rem(int pos) -> detached_ptr<item>;
    /**
     * Remove a specific item from player possession. The item is compared
     * by pointer. Contents of the item are removed as well.
     * @param it A pointer to the item to be removed. The item *must* exists
     * in the players possession (one can use @ref has_item to check for this).
     * @return A copy of the removed item.
     */
    auto i_rem_keep_contents(int idx) -> detached_ptr<item>;
    /** Sets invlet and adds to inventory if possible, drops otherwise.*/
    auto i_add_or_drop(detached_ptr<item>&& it) -> detached_ptr<item>;

    /** Only use for UI things. Returns all invlets that are currently used in
     * the player inventory, the weapon slot and the worn items. */
    auto allocated_invlets() const -> std::bitset<std::numeric_limits<char>::max()>;

    /**
     * Whether the player carries an active item of the given item type.
     */
    auto has_active_item(const itype_id& id) const -> bool;
    auto has_active_item_with_action(const std::string& use) const -> bool;
    auto remove_primary_weapon() -> detached_ptr<item>;
    auto has_mission_item(int mission_id) const -> bool;
    void remove_mission_items(int mission_id);
    /** Maximum thrown range with a given item, taking all active effects into account. */
    auto throw_range(const item&) const -> int;

    /** True if unarmed or wielding a weapon with the UNARMED_WEAPON flag */
    auto unarmed_attack() const -> bool;
    /// Checks for items, tools, and vehicles with the Lifting quality near the character
    /// returning the highest quality in range.
    auto best_nearby_lifting_assist() const -> int;

    /// Alternate version if you need to specify a different orign point for nearby vehicle sources
    /// of lifting used for operations on distant objects (e.g. vehicle installation/uninstallation)
    auto best_nearby_lifting_assist(const tripoint_bub_ms& world_pos) const -> int;

    // Inventory + weapon + worn (for death, etc)
    auto inv_dump() -> std::vector<item*>;

    auto inv_dump_remove() -> std::vector<detached_ptr<item>>;

    auto weight_carried() const -> units::mass;
    // TODO: See if we can move all weight_carried instances to this
    // Recalculating the cache requires this to be non-constant
    auto cached_weight_carried() -> units::mass;
    auto volume_carried() const -> units::volume;

    auto weight_carried_reduced_by(const excluded_stacks& without) const -> units::mass;
    auto volume_carried_reduced_by(const excluded_stacks& without) const -> units::volume;
    auto weight_capacity() const -> units::mass override;
    auto volume_capacity() const -> units::volume;
    auto volume_capacity_reduced_by(
        const units::volume& mod, const excluded_stacks& without = {}) const -> units::volume;

    auto can_pick_volume(const item& it) const -> bool;
    auto can_pick_volume(units::volume volume) const -> bool;
    auto can_pick_weight(const item& it, bool safe = true) const -> bool;
    auto can_pick_weight(units::mass weight, bool safe = true) const -> bool;
    /**
     * Checks if character stats and skills meet minimum requirements for the item.
     * Prints an appropriate message if requirements not met.
     * @param it Item we are checking
     * @param context optionally override effective item when checking contextual skills
     */
    auto can_use(const item& it, const item* context = nullptr) const -> bool;
    /**
     * Check character capable of wearing an item.
     * @param it Thing to be worn
     * @param with_equip_change If true returns if it could be worn if things were taken off
     */
    auto can_wear(const item& it, bool with_equip_change = false) const -> ret_val<bool>;
    /**
     * Wear specified item.  Item must be in characters possession (wielded or stored).
     * @param to_wear Item to wear
     * @param interactive If set, won't alert the player or drain moves on completion
     * @return nullopt on fail, pointer to newly worn item on success
     */
    auto wear_possessed(
        item& to_wear, bool interactive = true,
        std::optional<location_vector<item>::iterator> position = std::nullopt) -> bool;
    /**
     * Wear a copy of specified item.
     * @param to_wear Item to wear. Will be moved from if actually worn.
     * @param interactive If set, won't alert the player or drain moves on completion
     * @return the item if it was not worn
     */
    auto wear_item(
        detached_ptr<item>&& to_wear, bool interactive = true,
        std::optional<location_vector<item>::iterator> position = std::nullopt)
        -> detached_ptr<item>;

    /**
     * Wears an item in its default location with no checks.
     */
    void add_worn(detached_ptr<item>&& to_wear);

    /**
     * Check if character is capable of taking off given item.
     * @param it Item to be taken off
     * @param res If set, will expect to move item into the list.
     */
    auto can_takeoff(const item& it, bool dropping = true) const -> ret_val<bool>;
    /**
     * Take off an item. May start an activity.
     * @param it Item to take off
     * @param[out] res If set, moves resulting item into the list.
     * @return true on success
     */
    auto takeoff(item& it, std::vector<detached_ptr<item>>* res = nullptr) -> bool;

    /**
     * Returns true if the character is wielding something.
     * Note: this item may not actually be used to attack.
     */
    auto is_armed() const -> bool;

    /** Check whether character is capable of wielding given item. */
    auto can_wield(const item& it) const -> ret_val<bool>;
    /**
     * Removes currently wielded item (if any) and replaces it with the target item.
     * @param target replacement item to wield or null item to remove existing weapon without
     * replacing it
     * @return if the item was wielded or not
     */
    virtual auto wield(item& target) -> bool = 0;

    /**
     * Removes currently wielded item (if any) and replaces it with the target item.
     * @param target replacement item to wield or null item to remove existing weapon without
     * replacing it If the item was wielded target will be moved from, otherwise it will be left as
     * is.
     */
    virtual auto wield(detached_ptr<item>&& target) -> detached_ptr<item> = 0;

    /** Check whether character is capable of unwielding given item. */
    auto can_unwield(const item& it) const -> ret_val<bool>;
    /** Removes currently wielded item (if any) */
    auto unwield() -> bool;

    /**
     * Check player capable of swapping the side of a worn item.
     * @param it Thing to be swapped
     */
    auto can_swap(const item& it) const -> ret_val<bool>;

    void drop_invalid_inventory();
    /** Returns all items that must be taken off before taking off this item */
    auto get_dependent_worn_items(const item& it) const -> std::list<item*>;
    /** Drops an item to the specified location */
    void drop(item& loc, const tripoint_bub_ms& where);
    virtual void drop(
        const drop_locations& what, const tripoint_bub_ms& target, bool stash = false);

    virtual auto has_artifact_with(art_effect_passive effect) const -> bool;

    auto is_wielding(const item& target) const -> bool;

    auto covered_with_flag(const flag_id& flag, const body_part_set& parts) const -> bool;
    auto is_waterproof(const body_part_set& parts) const -> bool;
    // Carried items may leak radiation or chemicals
    auto leak_level(const flag_id& flag) const -> int;

    /**
     * Whether a tool or gun is potentially reloadable (optionally considering a specific ammo)
     * @param it Thing to be reloaded
     * @param ammo if set also check item currently compatible with this specific ammo or magazine
     * @note items currently loaded with a detachable magazine are considered reloadable
     * @note items with integral magazines are reloadable if free capacity permits (+/- ammo
     * matches)
     */
    auto can_reload(const item& it, const itype_id& ammo = itype_id()) const -> bool;

    /**
     * Calculate (but do not deduct) the number of moves required to reload an item with specified
     * quantity of ammo
     * @param it Item to calculate reload cost for
     * @param ammo either ammo or magazine to use when reloading the item
     * @param qty maximum units of ammo to reload. Capped by remaining capacity and ignored if
     * reloading using a magazine.
     */
    auto item_reload_cost(const item& it, item& ammo, int qty) const -> int;

    // --------------- Clothing Stuff ---------------
    /** Returns true if the player is wearing the item. */
    auto is_wearing(const item& itm) const -> bool;
    /** Returns true if the player is wearing an item of this type. */
    auto is_wearing(const itype_id& it) const -> bool;
    /** Returns true if the player is wearing the item on the given body part. */
    auto is_wearing_on_bp(const itype_id& it, const bodypart_id& bp) const -> bool;
    /** Returns true if the player is wearing an item with the given flag. */
    auto worn_with_flag(
        const flag_id& flag, const bodypart_id& bp = bodypart_str_id::NULL_ID()) const -> bool;
    /** Returns the first worn item with a given flag. */
    auto item_worn_with_flag(
        const flag_id& flag, const bodypart_id& bp = bodypart_str_id::NULL_ID()) const
        -> const item*;
    /** Returns true if the player is wearing an item with the given flag. */
    auto worn_with_quality(const quality_id& qual, const bodypart_id& bp) const -> bool;
    /** Returns the first worn item with a given quality. */
    auto item_worn_with_quality(const quality_id& qual, const bodypart_id& bp) const -> const item*;
    /** Returns true if the player is wearing an item with the given id. */
    auto worn_with_id(
        const itype_id& item_id, const bodypart_id& bp = bodypart_str_id::NULL_ID()) const -> bool;
    /** Returns the first worn item with a given id. */
    auto item_worn_with_id(
        const itype_id& item_id, const bodypart_id& bp = bodypart_str_id::NULL_ID()) const
        -> const item*;

    struct overlay_entry {
        std::string id;
        std::variant<std::monostate, const effect*, const item*, const mutation*, const bionic*>
            entry;
    };
    // drawing related stuff
    /**
     * Returns a list of the IDs of overlays on this character,
     * sorted from "lowest" to "highest".
     *
     * Only required for rendering.
     */
    auto get_overlay_ids() const -> std::vector<overlay_entry>;

    // --------------- Skill Stuff ---------------
    // These are calling the following with no_enchant = false -> for catalua bindings
    auto get_skill_level(const skill_id& ident) const -> int;
    auto get_skill_level(const skill_id& ident, const item& context) const -> int;

    auto get_skill_level(const skill_id& ident, const bool no_enchant) const -> int;
    auto get_skill_level(const skill_id& ident, const item& context, const bool no_enchant) const
        -> int;

    auto get_all_skills() const -> const SkillLevelMap&;
    auto get_skill_level_object(const skill_id& ident) -> SkillLevel&;
    auto get_skill_level_object(const skill_id& ident) const -> const SkillLevel&;

    void set_skill_level(const skill_id& ident, int level);
    void mod_skill_level(const skill_id& ident, int delta);
    /** Checks whether the character's skills meet the required */
    auto meets_skill_requirements(
        const std::map<skill_id, int>& req, const item* context = nullptr) const -> bool;
    /** Checks whether the character's skills meet the required */
    auto meets_skill_requirements(const construction& con) const -> bool;
    /** Checks whether the character's stats meets the stats required by the item */
    auto meets_stat_requirements(const item& it) const -> bool;
    /** Checks whether the character meets overall requirements to be able to use the item */
    auto meets_requirements(const item& it, const item* context = nullptr) const -> bool;
    /** Returns a string of missed requirements (both stats and skills) */
    auto enumerate_unmet_requirements(const item& it, const item* context = nullptr) const
        -> std::string;

    /** Returns the player's skill rust rate */
    auto rust_rate() const -> int;

    /** This handles giving xp for a skill */
    void practice(const skill_id& id, int amount, int cap = 99, bool suppress_warning = false);

    // Mental skills and stats
    /** Returns the player's reading speed */
    auto read_speed(bool return_stat_effect = true) const -> int;

    // --------------- Other Stuff ---------------

    /** return the calendar::turn the character expired */
    auto get_time_died() const -> time_point { return time_died; }
    /** set the turn the turn the character died if not already done */
    void set_time_died(const time_point& time) {
        if (time_died != calendar::before_time_starts) { time_died = time; }
    }
    // magic mod
    pimpl<known_magic> magic;

    void die(Creature* nkiller) override;

    auto get_name() const -> std::string override;

    auto get_grammatical_genders() const -> std::vector<std::string> override;

    /**
     * It is supposed to hide the query_yn to simplify player vs. npc code.
     */
    template <typename... Args> auto query_yn(const char* const msg, Args&&... args) const -> bool {
        return query_yn(string_format(msg, std::forward<Args>(args)...));
    }
    virtual auto query_yn(const std::string& msg) const -> bool = 0;

    auto is_immune_field(const field_type_id& fid) const -> bool override;
    /** Returns true is the player is protected from electric shocks */
    auto is_elec_immune() const -> bool override;
    /** Returns true if the player is immune to this kind of effect */
    auto is_immune_effect(const efftype_id&) const -> bool override;
    /** Returns true if the player is immune to this kind of damage */
    auto is_immune_damage(damage_type) const -> bool override;
    /** Returns true if the player is protected from radiation */
    auto is_rad_immune() const -> bool;
    /** Returns true if the player is immune to throws */
    auto is_throw_immune() const -> bool;
    /**
     * Returns >0 if character is sitting/lying and relatively inactive.
     * 1 represents sleep on comfortable bed, so anything above that should be rare.
     */
    auto rest_quality() const -> float;
    /**
     * Average hit points healed per turn.
     */
    auto healing_rate(float at_rest_quality) const -> float;
    /**
     * Average hit points healed per turn from healing effects.
     */
    auto healing_rate_medicine(float at_rest_quality, const bodypart_id& bp) const -> float;

    /**
     * Goes over all mutations, gets min and max of a value with given name
     * @return min( 0, lowest ) + max( 0, highest )
     */
    auto mutation_value(const std::string& val) const -> float;

    /**
     * Goes over all mutations, returning the sum of the social modifiers
     */
    auto get_mutation_social_mods() const -> social_modifiers;

    auto basic_symbol_color() const -> nc_color override;
    auto symbol_color() const -> nc_color override;

    auto extended_description() const -> std::string override;
    auto get_apperance_description() const -> std::vector<std::string>;
    /** Returns a random name from NAMES_* */
    void pick_name(bool bUseDefault = false);
    /** Get the idents of all base traits. */
    auto get_base_traits() const -> std::vector<trait_id>;
    /** Get the idents of all traits/mutations. */
    auto get_mutations(bool include_hidden = true) const -> std::vector<trait_id>;
    auto get_vision_modes() const -> const std::bitset<NUM_VISION_MODES>& {
        return vision_mode_cache;
    }
    /** Clear the skills map, setting all levels to 0 */
    void clear_skills();
    /** Empties the trait and mutations lists */
    void clear_mutations();
    /** Returns true if the player has crossed a mutation threshold
     *  Player can only cross one mutation threshold.
     */
    auto crossed_threshold() const -> bool;

    // --------------- Values ---------------
    std::string name; // Pre-cataclysm name, invariable
    bool male = true;

    // Threshold category if crossed
    mutation_category_id thresh_category = mutation_category_id::NULL_ID();
    // Threshold tier reached
    unsigned short thresh_tier = 0;

    location_vector<item> worn;
    // Means player sit inside vehicle on the tile he is now
    bool in_vehicle = false;
    bool hauling = false;

    activity_ptr stashed_outbounds_activity;
    activity_ptr stashed_outbounds_backlog;
    activity_ptr activity;
    std::list<activity_ptr> backlog;
    std::optional<tripoint_abs_ms> destination_point;
    itype_id last_item;
    efftype_id last_emote;

    // bio_portal_tap: persistent link to a powered portal for passive bionic charging.
    dimension_id bio_portal_tap_dim_id;
    tripoint_abs_ms bio_portal_tap_pos;
    bool bio_portal_tap_linked = false;

public:
    int scent = 0;
    pimpl<bionic_collection> my_bionics;
    pimpl<character_martial_arts> martial_arts_data;

    stomach_contents stomach;
    pimpl<consumption_history_t> consumption_history;

    int oxygen = 0;
    int tank_plut = 0;
    int reactor_plut = 0;
    int slow_rad = 0;

    int focus_pool = 0;
    std::set<mtype_id> known_monsters;
    int cash = 0;
    std::set<character_id> follower_ids;
    weak_ptr_fast<Creature> last_target;
    std::optional<tripoint_abs_ms> last_target_pos;
    /* crafting inventory cached time */
    time_point cached_time;

    std::vector<addiction> addictions;
    /** Adds an addiction to the player */
    void add_addiction(add_type type, int strength);
    /** Removes an addition from the player */
    void rem_addiction(add_type type);
    /** Returns true if the player has an addiction of the specified type */
    auto has_addiction(add_type type) const -> bool;
    /** Returns the intensity of the specified addiction */
    auto addiction_level(add_type type) const -> int;

private:
    std::unordered_set<perk_id> perks;

public:
    auto get_perks() const -> std::vector<perk_id>;
    /** Adds a perk to the player */
    void add_perk(const perk_id& perk);
    /** Removes a perk from the player */
    void remove_perk(const perk_id& perk);
    /** Checks if the player has a perk. */
    auto has_perk(const perk_id& perk) const -> bool;

    /** This character becomes familiar with creatures of the given type **/
    void set_knows_creature_type(const mtype_id& c);
    /** Returns a list of all monster types known by this character **/
    auto get_known_monsters() const -> const std::set<mtype_id>& { return known_monsters; }

    shared_ptr_fast<monster> mounted_creature;
    // for loading NPC mounts
    int mounted_creature_id = 0;
    // for vehicle work
    int activity_vehicle_part_index = -1;

    // Hauling items on the ground
    void start_hauling();
    void stop_hauling();
    auto is_hauling() const -> bool;

    // Gets item in inventory with id
    auto get_item_with_id(const itype_id& item_id, bool need_charges = false) const -> const item*;

    // Adds item(s) to inventory
    auto add_item_with_id(const itype_id& itype, int count = 1) -> item&;

    // Has a weapon, inventory item or worn item with id
    auto has_item_with_id(const itype_id& item_id, bool need_charges = false) const -> bool;

    // Has a weapon, inventory item or worn item with flag
    auto has_item_with_flag(const flag_id& flag, bool need_charges = false) const -> bool;
    /**
     * All items that have the given flag (@ref item::has_flag).
     */
    auto all_items_with_flag(const flag_id& flag, bool need_charges = false) const
        -> std::vector<item*>;

    // All items that have the given id
    auto all_items_with_id(const itype_id& item_id, bool need_charges = false) const
        -> std::vector<item*>;

    /**
     * All items in the character's inventory.
     */
    auto all_items(bool need_charges = false) const -> std::vector<item*>;

    /**
     * All items in the character's inventory, wielded and worn that match every given filter.
     */
    auto get_items_if(const std::vector<std::function<bool(const item&)>>& filters) const
        -> std::vector<item*>;

    /**
     * Removes and returns all items in the character's inventory, wielded and worn
     * that match every given filter.
     */
    auto remove_items_if(const std::vector<std::function<bool(const item&)>>& filters)
        -> std::vector<detached_ptr<item>>;


    auto has_charges(
        const itype_id& it, int quantity,
        const std::function<bool(const item&)>& filter = return_true<item>) const -> bool;

    // has_amount works ONLY for quantity.
    // has_charges works ONLY for charges.
    auto use_amount(
        itype_id it, int quantity,
        const std::function<bool(const item&)>& filter = return_true<item>)
        -> std::vector<detached_ptr<item>>;
    // Uses up charges
    auto use_charges_if_avail(const itype_id& it, int quantity) -> bool;

    // Uses up charges
    auto use_charges(
        const itype_id& what, int qty,
        const std::function<bool(const item&)>& filter = return_true<item>)
        -> std::vector<detached_ptr<item>>;

    auto has_fire(int quantity) const -> bool;
    void use_fire(int quantity);
    void assign_stashed_activity();
    auto check_outbounds_activity(player_activity& act) -> bool;
    auto restore_outbounds_activity() -> bool;
    /** Legacy activity assignment, does not work for any activites using
     * the new activity_actor class and may cause issues with resuming.
     * TODO: delete this once migration of activites to the activity_actor system is complete
     */
    void assign_activity(
        const activity_id& type, int moves = calendar::INDEFINITELY_LONG, int index = -1,
        int pos = INT_MIN, const std::string& name = "");
    /** Assigns activity to player, possibly resuming old activity if it's similar enough. */
    void assign_activity(std::unique_ptr<player_activity> act, bool allow_resume = true);
    /** Check if player currently has a given activity */
    auto has_activity(const activity_id& type) const -> bool;
    /** Check if player currently has any of the given activities */
    auto has_activity(const std::vector<activity_id>& types) const -> bool;
    auto remove_activity() -> std::unique_ptr<player_activity>;
    void resume_backlog_activity();
    void cancel_activity();
    void cancel_stashed_activity();
    auto get_stashed_activity() const -> player_activity&;
    auto remove_stashed_activity() -> std::unique_ptr<player_activity>;
    void set_stashed_activity(std::unique_ptr<player_activity>&& act);
    void set_stashed_activity(
        std::unique_ptr<player_activity>&& act, std::unique_ptr<player_activity>&& act_back);
    auto has_stashed_activity() const -> bool;
    void initialize_stomach_contents();

    /** Stable base metabolic rate due to traits */
    auto metabolic_rate_base() const -> float;
    /** Current metabolic rate due to traits, hunger, speed, etc. */
    auto metabolic_rate() const -> float;
    // Your mass + "kg/lbs"
    auto get_weight_string() const -> std::string;
    // gets the max value healthy you can be
    auto get_max_healthy() const -> int;
    // calculates the BMI
    auto bmi() const -> float;
    // returns amount of calories burned in a day given various metabolic factors
    auto bmr() const -> int;
    // Reset age and height to defaults for consistent test results
    void reset_chargen_attributes();
    // age in years, determined at character creation
    auto base_age() const -> int;
    void set_base_age(int age);
    void mod_base_age(int mod);
    // age in years
    auto age() const -> int;
    auto age_string() const -> std::string;
    // returns the height in cm
    auto base_height() const -> int;
    void set_base_height(int height);
    void mod_base_height(int mod);
    auto height_string() const -> std::string;
    // returns the height of the player character in cm
    auto height() const -> int;
    // returns bodyweight of the Character
    auto bodyweight() const -> units::mass;
    // returns total weight of installed bionics
    auto bionics_weight() const -> units::mass;

    /** Returns overall bashing resistance for the bodypart_id */
    auto get_armor_bash(bodypart_id bp) const -> int override;
    /** Returns overall cutting resistance for the bodypart_id */
    auto get_armor_cut(bodypart_id bp) const -> int override;
    /** Returns overall bullet resistance for the bodypart_id */
    auto get_armor_bullet(bodypart_id bp) const -> int override;
    /** Returns bashing resistance from the creature and armor only */
    auto get_armor_bash_base(bodypart_id bp) const -> int override;
    /** Returns cutting resistance from the creature and armor only */
    auto get_armor_cut_base(bodypart_id bp) const -> int override;
    /** Returns cutting resistance from the creature and armor only */
    auto get_armor_bullet_base(bodypart_id bp) const -> int override;
    /** Returns overall env_resist on a bodypart_id */
    auto get_env_resist(bodypart_id bp) const -> int override;
    /** Returns overall acid resistance for the body part */
    auto get_armor_acid(bodypart_id bp) const -> int;
    /** Returns overall resistance to given type on the bod part */
    auto get_armor_type(damage_type dt, bodypart_id bp) const -> int override;
    auto get_all_armor_type(
        damage_type dt, const std::map<bodypart_id, std::vector<const item*>>& clothing_map) const
        -> std::map<bodypart_id, int>;
    /**
     * Returns the total normal hearing protection of a characters worn items, in dB spl.
     * If bool advanced is true, gets the advanced hearing protection.
     */
    auto get_char_hearing_protection(bool advanced = false) const -> int;

    auto get_stim() const -> int;
    void set_stim(int new_stim);
    void mod_stim(int mod);

    auto get_rad() const -> int;
    void set_rad(int new_rad);
    void mod_rad(int mod);

    auto get_stamina() const -> int;
    auto get_stamina_max() const -> int;
    void set_stamina(int new_stamina);
    void mod_stamina(int mod);
    void mod_stamina(int mod, bool skill);
    void burn_move_stamina(int moves);
    auto stamina_burn_cost_modifier() const -> float;
    auto running_move_cost_modifier() const -> float;
    /** Regenerates stamina */
    void update_stamina(int turns);

    auto get_inv() -> location_inventory& { return inv; };

protected:
    void on_damage_of_type(int adjusted_damage, damage_type type, const bodypart_id& bp) override;
    location_inventory inv;

private:
    units::mass worn_weight_cache;
    bool worn_weight_cache_dirty = true;
    units::mass wielded_weight_cache;
    bool wielded_weight_cache_drity = true;

public:
    /** Called when an item is worn */
    void on_item_wear(item& it);
    /** Called when an item is taken off */
    void on_item_takeoff(item& it);
    /** Called when effect intensity has been changed */
    void on_effect_int_change(
        const efftype_id& effect_type, int intensity, const bodypart_str_id& bp) override;
    /** Called when a mutation is gained */
    void on_mutation_gain(const trait_id& mid);
    /** Called when a mutation is lost */
    void on_mutation_loss(const trait_id& mid);
    /** Called when a stat is changed */
    void on_stat_change(const std::string& stat, int value) override;

    /** Removes "sleep" and "lying_down" */
    virtual void wake_up();
    // how loud a character can shout. based on mutations and clothing
    auto get_shout_volume() const -> int;
    // shouts a message
    void shout(std::string msg = "", bool order = false);
    // Signals the player's location to the nemesis horde.
    void signal_nemesis();
    /** Handles Character vomiting effects */
    void vomit();

    std::map<mutation_category_id, int> mutation_category_level;

    auto adjust_for_focus(int amount) const -> int;
    void update_type_of_scent(bool init = false);
    void update_type_of_scent(const trait_id& mut, bool gain = true);
    void set_type_of_scent(const scenttype_id& id);
    auto get_type_of_scent() const -> scenttype_id;
    /**restore scent after masked_scent effect run out or is removed by water*/
    void restore_scent();
    /** Modifies intensity of painkillers  */
    void mod_painkiller(int npkill);
    /** Sets intensity of painkillers  */
    void set_painkiller(int npkill);
    /** Returns intensity of painkillers  */
    auto get_painkiller() const -> int;
    void react_to_felt_pain(int intensity);

    /** Modifies a pain value by player traits before passing it to Creature::mod_pain() */
    void mod_pain(int npain) override;
    /** Sets new intensity of pain an reacts to it */
    void set_pain(int npain) override;
    auto get_pain() const -> int override;
    /** Returns perceived pain (reduced with painkillers)*/
    auto get_perceived_pain() const -> int override;

    void spores();
    void blossoms();

    /** Handles rooting effects */
    void rooted_message() const;
    void rooted();

    /** Adds "sleep" to the player */
    void fall_asleep();
    void fall_asleep(const time_duration& duration);
    /** Checks to see if the player is using floor items to keep warm, and return the name of one
     * such item if so */
    auto is_snuggling() const -> std::string;

    auto power_rating() const -> float override;
    auto speed_rating() const -> float override;

    /** Returns the item in the player's inventory with the highest of the specified quality*/
    auto item_with_best_of_quality(const quality_id& qid) -> item&;
    /**
     * Check whether the this player can see the other creature with infrared. This implies
     * this player can see infrared and the target is visible with infrared (is warm).
     * And of course a line of sight exists.
     */
    auto sees_with_infrared(const Creature& critter) const -> bool;
    // Do parts of place_corpse, but without the corpse, for things like ressurection
    void drop_inv(const int count);
    // Put corpse+inventory on map at the place where this is.
    void place_corpse();
    // Put corpse+inventory on defined om tile
    void place_corpse(const tripoint_abs_omt& om_target);

    /** Returns the player's modified base movement cost */
    auto run_cost(int base_cost, bool diag = false) const -> int;

    auto get_legacy_pathfinding_settings() const -> const pathfinding_settings& override;
    auto get_legacy_path_avoid() const -> std::set<tripoint_bub_ms> override;

    auto get_pathfinding_pair() const -> std::pair<PathfindingSettings, RouteSettings> override;

    /** Route for overmap scale traveling */
    std::vector<tripoint_abs_omt> omt_path;
    /**
     * Get all hostile creatures currently visible to this player.
     */
    auto get_hostile_creatures(int range) const -> std::vector<Creature*>;

    /**
     * Returns all creatures that this player can see and that are in the given
     * range. This player object itself is never included.
     * The player character (g->u) is checked and might be included (if applicable).
     * @param range The maximal distance (@ref rl_dist), creatures at this distance or less
     * are included.
     */
    auto get_visible_creatures(int range) const -> std::vector<Creature*>;
    /** Returns an enumeration of visible mutations with colors */
    auto visible_mutations(int visibility_cap) const -> std::string;
    auto get_destination_activity() const -> player_activity&;
    void set_destination_activity(std::unique_ptr<player_activity>&& new_destination_activity);
    auto clear_destination_activity() -> std::unique_ptr<player_activity>;
    /** Returns warmth provided by armor, etc. */
    auto warmth(const std::map<bodypart_id, std::vector<const item*>>& clothing_map) const
        -> std::map<bodypart_id, int>;
    /** Can the player lie down and cover self with blankets etc. **/
    auto can_use_floor_warmth() const -> bool;
    /**
     * Warmth from terrain, furniture, vehicle furniture and traps.
     * Can be negative.
     **/
    static auto floor_bedding_warmth(const tripoint_bub_ms& pos) -> units::temperature_delta;
    /** Warmth from clothing on the floor **/
    static auto floor_item_warmth(const tripoint_bub_ms& pos) -> units::temperature_delta;
    /** Final warmth from the floor **/
    auto floor_warmth(const tripoint_bub_ms& pos) const -> units::temperature_delta;

    /** Correction factor of the body temperature due to traits and mutations **/
    auto bodytemp_modifier_traits(bool overheated) const -> units::temperature_delta;
    /** Correction factor of the body temperature due to traits and mutations for player lying on
     * the floor **/
    auto bodytemp_modifier_traits_floor() const -> units::temperature_delta;
    /** Value of the body temperature corrected by climate control **/
    auto temp_corrected_by_climate_control(units::temperature temperature, bodypart_id id)
        -> units::temperature;

    auto in_sleep_state() const -> bool override;

    /** Set vitamin deficiency/excess disease states dependent upon current vitamin levels */
    void update_vitamins(const vitamin_id& vit);
    /**
     * Check current level of a vitamin
     *
     * Accesses level of a given vitamin.  If the vitamin_id specified does not
     * exist then this function simply returns 0.
     *
     * @param vit ID of vitamin to check level for.
     * @returns current level for specified vitamin
     */
    auto vitamin_get(const vitamin_id& vit) const -> int;
    /**
     * Sets level of a vitamin or returns false if id given in vit does not exist
     *
     * @note status effects are still set for deficiency/excess
     *
     * @param[in] vit ID of vitamin to adjust quantity for
     * @param[in] qty Quantity to set level to
     * @returns false if given vitamin_id does not exist, otherwise true
     */
    auto vitamin_set(const vitamin_id& vit, int qty) -> bool;
    /**
     * Add or subtract vitamins from character storage pools
     * @param vit ID of vitamin to modify
     * @param qty amount by which to adjust vitamin (negative values are permitted)
     * @param capped if true prevent vitamins which can accumulate in excess from doing so
     * @return adjusted level for the vitamin or zero if vitamin does not exist
     */
    auto vitamin_mod(const vitamin_id& vit, int qty, bool capped = true) -> int;
    void vitamins_mod(const std::map<vitamin_id, int>&, bool capped = true);
    /** Get vitamin usage rate (minutes per unit) accounting for bionics, mutations and effects */
    auto vitamin_rate(const vitamin_id& vit) const -> time_duration;

    /** Handles the nutrition value for a comestible **/
    auto nutrition_for(const item& comest) const -> int;
    /** Can the food be [theoretically] eaten no matter the consequen
    ces? */
    auto can_eat(const item& food) const -> ret_val<edible_rating>;
    /**
     * Same as @ref can_eat, but takes consequences into account.
     * Asks about them if @param interactive is true, refuses otherwise.
     * Consequences are computed with @param overrides applied, if given
     * (see the Lua consume callbacks).
     */
    auto will_eat(
        const item& food, bool interactive = false, const consume_overrides& overrides = {}) const
        -> ret_val<edible_rating>;
    /** Determine character's capability of recharging their CBMs. */
    auto can_feed_furnace_with(const item& it) const -> bool;
    auto get_cbm_rechargeable_with(const item& it) const -> rechargeable_cbm;
    auto get_acquirable_energy(const item& it, rechargeable_cbm cbm) const -> int;
    auto get_acquirable_energy(const item& it) const -> int;

    /**
     * Recharge CBMs whenever possible.
     * @return true when recharging was successful.
     */
    auto feed_furnace_with(item& it) -> bool;
    auto fuel_bionic_with(item& it) -> bool;
    /** Used to apply stimulation modifications from food and medication **/
    void modify_stimulation(const islot_comestible& comest);
    /** Used to apply fatigue modifications from food and medication **/
    void modify_fatigue(const islot_comestible& comest);
    /** Used to apply radiation from food and medication **/
    void modify_radiation(const islot_comestible& comest);
    /** Used to apply addiction modifications from food and medication **/
    void modify_addiction(const islot_comestible& comest);
    /** Used to apply health modifications from food and medication **/
    void modify_health(const islot_comestible& comest);
    /** Handles the effects of consuming an item */
    auto consume_effects(item& food, const consume_overrides& overrides = {}) -> bool;
    /** Check character's capability of consumption overall */
    auto can_consume(const item& it) const -> bool;
    /** True if the character has enough skill (in cooking or survival) to estimate time to rot */
    auto can_estimate_rot() const -> bool;
    /** Check whether character can consume this very item */
    auto can_consume_as_is(const item& it) const -> bool;
    auto can_consume_for_bionic(const item& it) const -> bool;
    /**
     * Returns a reference to the item itself (if it's consumable),
     * the first of its contents (if it's consumable) or null item otherwise.
     * WARNING: consumable does not necessarily guarantee the comestible type.
     */
    auto get_consumable_from(item& it) const -> item&;

    /**
     * Consume item (food, fuel, medicine, ...) at given location @p target .
     */
    void consume(item& target);

    /**
     * Consume given item (food, fuel, medicine, ...).
     * @returns the remaining charges if any
     */
    auto consume_item(detached_ptr<item>&& target) -> detached_ptr<item>;

    /**
     * Consume an item as medication.
     * @param target Item consumed. Must be a medication or a container of medication.
     * @returns remaining charges if any
     */
    auto consume_med(item& target) -> bool;

    /** Used for eating entered comestible, returns remaining charges if any */
    auto eat(item& food, bool force = false) -> bool;

    /** Get calorie & vitamin contents for a comestible, taking into
     * account character traits */
    /** Get range of possible nutrient content, for a particular recipe,
     * depending on choice of ingredients */
    auto compute_nutrient_range(
        const item&, const recipe_id&, const cata::flat_set<flag_id>& extra_flags = {}) const
        -> std::pair<nutrients, nutrients>;
    /** Same, but across arbitrary recipes */
    auto compute_nutrient_range(const itype_id&, const cata::flat_set<flag_id>& extra_flags = {})
        const -> std::pair<nutrients, nutrients>;
    /** Returns allergy type or MORALE_NULL if not allergic for this character */
    auto allergy_type(const item& food) const -> morale_type;
    auto compute_effective_nutrients(const item&) const -> nutrients;
    /** Returns true if the character is wearing something on the entered body part */
    auto wearing_something_on(const bodypart_id& bp) const -> bool;
    /** Returns true if the character is wearing something occupying the helmet slot */
    auto is_wearing_helmet() const -> bool;
    /** Returns the total encumbrance of all SKINTIGHT and HELMET_COMPAT items coveringi
     *  the head */
    auto head_cloth_encumbrance() const -> int;
    /** Same as footwear factor, but for arms */
    auto armwear_factor() const -> double;
    /** Returns 1 if the player is wearing an item of that count on one foot, 2 if on both,
     *  and zero if on neither */
    auto shoe_type_count(const itype_id& it) const -> int;
    /** Returns 1 if the player is wearing something on both feet, .5 if on one,
     *  and 0 if on neither */
    auto footwear_factor() const -> double;
    /** Returns true if the player is wearing something on their feet that is not SKINTIGHT */
    auto is_wearing_shoes(const side& which_side = side::BOTH) const -> bool;

    /** Swap side on which item is worn; returns false on fail. If interactive is false, don't alert
     * player or drain moves */
    auto change_side(item& it, bool interactive = true) -> bool;
    auto change_side(item* it, bool interactive = true) -> bool;

    auto get_check_encumbrance() const -> bool { return check_encumbrance; }
    void set_check_encumbrance(bool new_check) { check_encumbrance = new_check; }
    /** Ticks down morale counters and removes them */
    void update_morale(const time_duration& duration = 1_minutes);
    /** Ensures persistent morale effects are up-to-date */
    void apply_persistent_morale();
    /** Used to apply morale modifications from food and medication **/
    void modify_morale(item& food, int nutr = 0, const consume_overrides& overrides = {});
    // Modified by traits, &c
    auto get_morale_level() const -> int;
    void add_morale(
        const morale_type& type, int bonus, int max_bonus = 0,
        const time_duration& duration = 1_hours, const time_duration& decay_start = 30_minutes,
        bool capped = false, const itype* item_type = nullptr);
    auto has_morale(const morale_type& type) const -> bool;
    auto get_morale(const morale_type& type) const -> int;
    void rem_morale(const morale_type& type);
    void clear_morale();
    auto has_morale_to_read() const -> bool;
    auto has_morale_to_craft() const -> bool;
    auto crafting_inventory(bool clear_path) -> const inventory&;
    auto crafting_inventory(
        const tripoint_bub_ms& src_pos = tripoint_bub_ms::zero(), int radius = PICKUP_RANGE,
        bool clear_path = true) -> const inventory&;
    void invalidate_crafting_inventory();

    /** Returns all known recipes. */
    auto get_learned_recipes() const -> const recipe_subset&;

    auto knows_recipe(const recipe* rec) const -> bool;
    /** Forgets every learned recipe; autolearned ones are re-evaluated on next query. */
    void forget_all_recipes();
    void learn_recipe(const recipe* rec);
    auto can_learn_by_disassembly(const recipe& rec) const -> bool;

    /** Checks permanent morale for consistency and recovers it when an inconsistency is found. */
    auto check_and_recover_morale() -> bool;

    /** Handles the enjoyability value for a comestible. First value is enjoyability, second is cap.
     * **/
    auto fun_for(const item& comest) const -> std::pair<int, int>;

    /** Handles a large number of timers decrementing and other randomized effects */
    void suffer();
    /** Handles mitigation and application of radiation */
    auto irradiate(float rads, bool bypass = false) -> bool;

    /** Creates an auditory hallucination */
    void sound_hallu();

    /** Drenches the player with water, saturation is the percent gotten wet */
    void drench(int saturation, const body_part_set& flags, bool ignore_waterproof);
    /** Recalculates morale penalty/bonus from wetness based on mutations, equipment and temperature
     */
    void apply_wetness_morale(const units::temperature& temperature);
    auto short_description_parts() const -> std::vector<std::string>;
    auto short_description() const -> std::string;
    auto print_info(const catacurses::window& w, int vStart, int vLines, int column) const
        -> int override;
    // Checks whether a player can hear a sound at a given volume and location.
    auto can_hear(const tripoint_bub_ms& source, int volume) const -> bool;
    // Returns a multiplier indicating the keenness of a player's hearing.
    auto hearing_ability() const -> float;

    using trap_map = std::map<tripoint_abs_ms, std::string>;
    auto knows_trap(const tripoint_bub_ms& pos) const -> bool;
    void add_known_trap(const tripoint_bub_ms& pos, const trap& t);

    /** Called when character triggers a trap, returns true if they don't set it off */
    auto avoid_trap(const tripoint_bub_ms& pos, const trap& tr) const -> bool override;

    // see Creature::sees
    auto sees(
        const tripoint_bub_ms& t, bool is_player = false, int range_limit = 0,
        double range_mod = 1) const -> bool override;
    // see Creature::sees
    auto sees(const Creature& critter) const -> bool override;
    auto attitude_to(const Creature& other) const -> Attitude override;

    // used in debugging all health
    auto get_lowest_hp() const -> int;
    auto has_weapon() const -> bool override;
    void shift_destination(point_rel_ms shift);
    // Auto move methods
    void set_destination(const std::vector<tripoint_bub_ms>& route);
    void set_destination(
        const std::vector<tripoint_bub_ms>& route,
        std::unique_ptr<player_activity> new_destination_activity);
    auto clear_destination() -> std::unique_ptr<player_activity>;
    auto has_distant_destination() const -> bool;

    // true if the player is auto moving, or if the player is going to finish
    // auto moving but the destination is not yet reset, such as in avatar_action::move
    auto is_auto_moving() const -> bool;
    // true if there are further moves in the auto move route
    auto has_destination() const -> bool;
    // true if player has destination activity AND is standing on destination tile
    auto has_destination_activity() const -> bool;
    // starts destination activity and cleans up to ensure it is called only once
    void start_destination_activity();
    auto get_auto_move_route() -> std::vector<tripoint_bub_ms>&;
    auto get_next_auto_move_direction() -> action_id;
    auto defer_move(const tripoint_bub_ms& next) -> bool;

protected:
    Character();

    // Absolute world position. bub_pos() is derived from this at call time.
    tripoint_abs_ms position;

    /** Bonuses to stats, calculated each turn */
    int str_bonus = 0;
    int dex_bonus = 0;
    int per_bonus = 0;
    int int_bonus = 0;

    /** How healthy the character is. */
    float healthy = 0;
    float healthy_mod = 0;

    /** age in years at character creation */
    int init_age = 25;
    /**height at character creation*/
    int init_height = 175;
    /** Size class of character. */
    creature_size size_class = creature_size::medium;

    trap_map known_traps;
    pimpl<char_encumbrance_data> encumbrance_cache;

public:
    /**
     * Traits / mutations of the character. Key is the mutation id (it's also a valid
     * key into @ref mutation_data), the value describes the status of the mutation.
     * If there is not entry for a mutation, the character does not have it. If the map
     * contains the entry, the character has the mutation.
     */
    mutation_collection my_mutations;
    time_point last_sleep_check = calendar::turn_zero;
    bool bio_soporific_powered_at_last_sleep_check = false;

protected:
    /**
     * Contains mutation ids of the base traits.
     */
    std::unordered_set<trait_id> my_traits;
    /**
     * Pointers to mutation branches in @ref my_mutations.
     */
    std::vector<const mutation_branch*> cached_mutations;

    void store(JsonOut& json) const;
    void load(const JsonObject& data);

    // --------------- Values ---------------
    /** Character skills. */
    pimpl<SkillLevelMap> _skills;
    /** Stamp of character skills. @ref learned_recipes are valid only with this set of skills. */
    mutable pimpl<SkillLevelMap> autolearn_skills_stamp;
    /** Subset of learned recipes. Needs to be mutable for lazy initialization. */
    mutable pimpl<recipe_subset> learned_recipes;

    // Cached vision values.
    std::bitset<NUM_VISION_MODES> vision_mode_cache;
    // "Raw" night vision range - just stats+mutations+items
    float nv_range = 0;
    int sight_max = 0;

    // turn the character expired, if calendar::before_time_starts it has not been set yet.
    // TODO: change into an optional<time_point>
    time_point time_died = calendar::before_time_starts;

    /**
     * Cache for pathfinding settings.
     * Most of it isn't changed too often, hence mutable.
     */
    mutable pimpl<pathfinding_settings> path_settings;

    // faction API versions
    // 2 - allies are in your_followers faction; NPCATT_FOLLOW is follower but not an ally
    // 0 - allies may be in your_followers faction; NPCATT_FOLLOW is an ally (legacy)
    // faction API versioning
    int faction_api_version = 2;
    // A temp variable used to inform the game which faction to link
    faction_id fac_id;
    faction* my_fac = nullptr;

    character_movemode move_mode = CMM_WALK;
    /** Current deficiency/excess quantity for each vitamin */
    std::map<vitamin_id, int> vitamin_levels;

    pimpl<player_morale> morale;

public:
    /**
     * Map body parts to their total exposure, from 0.0 (fully covered) to 1.0 (buck naked).
     * Clothing layers are multiplied, ex. two layers of 50% coverage will leave only 25% exposed.
     * Used to determine suffering effects of albinism and solar sensitivity.
     */
    auto bodypart_exposure() -> std::map<bodypart_id, float>;

private:
    /** suffer() subcalls */
    void suffer_water_damage(const mutation_branch& mdata);
    void suffer_mutation_power(const mutation_branch& mdata, char_trait_data& tdata);
    void suffer_while_underwater();
    void suffer_from_addictions();
    void suffer_while_awake(int current_stim);
    void suffer_while_asleep();
    void suffer_from_chemimbalance();
    void suffer_from_schizophrenia();
    void suffer_from_asthma(int current_stim);
    void suffer_feral_kill_withdrawl();
    void suffer_in_sunlight();
    void suffer_from_sunburn();
    void suffer_from_other_mutations();
    void suffer_from_radiation();
    void suffer_from_bad_bionics();
    void suffer_from_artifacts();
    void suffer_from_stimulants(int current_stim);
    void suffer_without_sleep(int sleep_deprivation);
    /**
     * Check whether the other creature is in range and can be seen by this creature.
     * @param critter Creature to check for visibility
     * @param range The maximal distance (@ref rl_dist), creatures at this distance or less
     * are included.
     */
    auto is_visible_in_range(const Creature& critter, int range) const -> bool;

    activity_ptr destination_activity;
    // A unique ID number, assigned by the game class. Values should never be reused.
    character_id id;

    units::energy power_level;
    units::energy max_power_level;

    /** Needs (hunger, starvation, thirst, fatigue, etc.) */
    int stored_calories = 0;

    int thirst = 0;
    int stamina = 0;

    int fatigue = 0;
    int sleep_deprivation = 0;
    bool check_encumbrance = true;

    int stim = 0;
    int pkill = 0;

    int radiation = 0;

    std::vector<tripoint_bub_ms> auto_move_route;
    // Used to make sure auto move is canceled if we stumble off course
    std::optional<tripoint_bub_ms> next_expected_position;
    scenttype_id type_of_scent;

    struct weighted_int_list<std::string> melee_miss_reasons;

    int cached_moves = 0;
    tripoint_bub_ms cached_position;
    inventory cached_crafting_inventory;

    mutable std::array<double, npc_ai_info::num_npc_ai_info> npc_ai_info_cache;

    // safe_reference_anchor anchor;

protected:
    // a cache of all active enchantment values.
    // is recalculated every turn in Character::recalculate_enchantment_cache
    pimpl<enchantment> enchantment_cache;
    // for enchantment mutations sprite display, recalculated alongside the cache
    std::vector<std::pair<const enchantment*, enchantment_source>> enchantment_sources;

    /** Amount of time the player has spent in each overmap tile. */
    std::unordered_map<point_abs_omt, time_duration> overmap_time;

public:
    time_point next_climate_control_check;
    bool last_climate_control_ret = false;

    void set_underwater(bool x) override;

    void clear_npc_ai_info_cache(npc_ai_info key) const;
    void set_npc_ai_info_cache(npc_ai_info key, double val) const;
    auto get_npc_ai_info_cache(npc_ai_info key) const -> std::optional<double>;

    // Crafting funcs
public:
    // Checks crafting inventory for books providing the requested recipe.
    // Then checks nearby NPCs who could provide it too.
    // Returns -1 to indicate recipe not found, otherwise difficulty to learn.
    auto has_recipe(
        const recipe* r, const inventory& crafting_inv, const std::vector<npc*>& helpers) const
        -> int;
    auto has_recipe_requirements(const recipe& rec) const -> bool;

    auto studied_all_recipes(const itype& book) const -> bool;

    /** Returns all recipes that are known from the books (either in inventory or nearby). */
    auto get_recipes_from_books(
        const inventory& crafting_inv, const recipe_filter& filter = nullptr) const
        -> recipe_subset;
    /**
     * Returns all available recipes (from books and npc companions)
     * @param crafting_inv Current available items to craft
     * @param helpers List of NPCs that could help with crafting.
     * @param filter If set, will return only recipes that match the filter (should be much faster).
     */
    auto get_available_recipes(
        const inventory& crafting_inv, const std::vector<npc*>* helpers = nullptr,
        recipe_filter filter = nullptr) const -> recipe_subset;

    /** For use with in progress crafts */
    auto available_assistant_count(const recipe& rec) const -> int;
    /**
     * Time to craft not including speed multiplier
     */
    auto base_time_to_craft(const recipe& rec, int batch_size = 1) const -> int;
    /**
     * Expected time to craft a recipe, with assumption that multipliers stay constant.
     */
    auto expected_time_to_craft(
        const recipe& rec, int batch_size = 1, bool in_progress = false) const -> int;
    auto get_eligible_containers_for_crafting() const -> std::vector<const item*>;
    auto check_eligible_containers_for_crafting(const recipe& rec, int batch_size = 1) const
        -> bool;
    auto can_make(const recipe* r, int batch_size = 1) -> bool; // have components?
    /**
     * Returns true if the player can start crafting the recipe with the given batch size
     * The player is not required to have enough tool charges to finish crafting, only to
     * complete the first step (total / 20 + total % 20 charges)
     */
    auto can_start_craft(const recipe* rec, recipe_filter_flags, int batch_size = 1) -> bool;
    auto making_would_work(const recipe_id& id_to_make, int batch_size) -> bool;

    /**
     * Start various types of crafts
     * @param loc the location of the workbench. tripoint_zero indicates crafting from inventory.
     */
    void craft(const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    void recraft(const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    void long_craft(const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    void make_craft(
        const recipe_id& id, int batch_size, const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    void make_all_craft(
        const recipe_id& id, int batch_size, const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    /** consume components and create an active, in progress craft containing them */
    auto start_craft(craft_command& command, const tripoint_bub_ms& loc) -> item*;
    /**
     * Calculate a value representing the success of the player at crafting the given recipe,
     * taking player skill, recipe difficulty, npc helpers, and player mutations into account.
     * @param making the recipe for which to calculate
     * @return a value >= 0.0 with >= 1.0 representing unequivocal success
     */
    auto crafting_success_roll(const recipe& making) const -> double;
    /**
     * Check if the player meets the requirements to continue the in progress craft and if
     * unable to continue print messages explaining the reason.
     * If the craft is missing components due to messing up, prompt to consume new ones to
     * allow the craft to be continued.
     * @param craft the currently in progress craft
     * @return if the craft can be continued
     */
    auto can_continue_craft(item& craft) -> bool;
    /**
     * Handle skill gain for player and followers during crafting
     * @param craft the currently in progress craft
     * @param multiplier what factor to multiply the base skill gain by.  This is used to apply
     * multiple steps of incremental skill gain simultaneously if needed.
     */
    void craft_skill_gain(const item& craft, const int& multiplier);

    auto select_requirements(
        const std::vector<const requirement_data*>&, int batch, const inventory&,
        const std::function<bool(const item&)>& filter) const -> const requirement_data*;
    auto select_item_component(
        const std::vector<item_comp>& components, int batch, inventory& map_inv,
        bool can_cancel = false, const std::function<bool(const item&)>& filter = return_true<item>,
        bool player_inv = true) -> comp_selection<item_comp>;
    auto consume_items(
        const comp_selection<item_comp>& is, int batch,
        const std::function<bool(const item&)>& filter = return_true<item>)
        -> std::vector<detached_ptr<item>>;
    auto consume_items(
        map& m, const comp_selection<item_comp>& is, int batch, const tripoint_bub_ms& origin,
        int radius, const std::function<bool(const item&)>& filter = return_true<item>)
        -> std::vector<detached_ptr<item>>;
    auto consume_items(
        const std::vector<item_comp>& components, int batch = 1,
        const std::function<bool(const item&)>& filter = return_true<item>)
        -> std::vector<detached_ptr<item>>;
    /** Consume tools for the next multiplier * 5% progress of the craft */
    auto craft_consume_tools(item& craft, int mulitplier, bool start_craft) -> bool;
    void consume_tools(const comp_selection<tool_comp>& tool, int batch);
    void consume_tools(
        map& m, const comp_selection<tool_comp>& tool, int batch,
        const tripoint_bub_ms& origin = tripoint_bub_ms::zero(), int radius = PICKUP_RANGE);
    void consume_tools(
        const std::vector<tool_comp>& tools, int batch = 1,
        const std::string& hotkeys = DEFAULT_HOTKEYS);
    void make_craft_with_command(
        const recipe_id& id_to_make, int batch_size, bool is_long = false,
        const tripoint_bub_ms& loc = tripoint_bub_ms::zero());
    pimpl<craft_command> last_craft;

    recipe_id lastrecipe;
    int last_batch = 0;
    itype_id lastconsumed; // used in crafting.cpp and construction.cpp

public:
    /**
     * Remove charges from a specific item (given by its item position).
     * The item must exist and it must be counted by charges.
     * @param position Item position of the item.
     * @param quantity The number of charges to remove, must not be larger than
     * the current charges of the item.
     * @return An item that contains the removed charges, it's effectively a
     * copy of the item with the proper charges.
     */
    auto reduce_charges(int position, int quantity) -> detached_ptr<item>;
    /**
     * Remove charges from a specific item (given by a pointer to it).
     * Otherwise identical to @ref reduce_charges(int,int)
     * @param it A pointer to the item, it *must* exist.
     * @param quantity How many charges to remove
     * @return An item that contains the removed charges, it's effectively a
     * copy of the item with the proper charges.
     */
    auto reduce_charges(item* it, int quantity) -> detached_ptr<item>;

    // sound
    int volume = 0;
    // Relative direction of a grab, add to posx, posy to get the coordinates of the grabbed thing.
    tripoint_rel_ms grab_point = tripoint_rel_ms::zero();
};

auto get_player_character() -> Character&;

// TODO: Move to its own file (it's not Character-specific)
namespace vision {
/**
 * Returns the light level that darkness will have at this range from player.
 * Assumes pure air transparency.
 */
auto threshold_for_nv_range(float range) -> float;

auto nv_range_from_per(int per) -> float;
auto nv_range_from_eye_encumbrance(int enc) -> float;
} // namespace vision

namespace warmth {

auto from_clothing(const std::map<bodypart_id, std::vector<const item*>>& clothing_map)
    -> std::map<bodypart_id, int>;
auto bonus_from_clothing(const std::map<bodypart_id, std::vector<const item*>>& clothing_map)
    -> std::map<bodypart_id, int>;
auto from_effects(const Character& c) -> std::map<bodypart_id, int>;

/** Returns wind resistance provided by armor, etc **/
auto wind_resistance_from_clothing(
    const std::map<bodypart_id, std::vector<const item*>>& clothing_map)
    -> std::map<bodypart_id, int>;

/** Define color for displaying the body temperature */
auto bodytemp_color(const Character& c, const bodypart_str_id& bp) -> nc_color;
} // namespace warmth

/** Returns true if the player has a psyshield artifact, or sometimes if wearing tinfoil */
auto has_psy_protection(const Character& c, int partial_chance) -> bool;

/// Counter that changes whenever the traits of a character may change: a mutation is gained or
/// lost, or an enchantment grants or removes one. Lua caches of trait checks compare it.
auto character_trait_generation() -> int;

/// Forgets the body temperature inputs that activity skips reuse, so a new or loaded game
/// calculates them again.
auto reset_skip_bodytemp_cache() -> void;
