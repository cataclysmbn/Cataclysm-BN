#pragma once

#include "game/game_constants.h"
#include "math/coordinates.h"
#include "utils/type_id.h"

#include <map>
#include <optional>
#include <vector>

class aim_activity_actor;
class avatar;
class Character;
class Creature;
class dispersion_sources;
class gun_mode;
class item;
class item_location;
class map;
class player;
class spell;
class turret_data;
class vehicle;
class shape;
class shape_factory;
struct itype;
struct projectile;
struct vehicle_part;
struct dealt_damage_instance;
struct dealt_projectile_attack;
struct damage_instance;
template <typename T> class detached_ptr;

namespace target_handler {
// Trajectory to target. Empty if selection was aborted or player ran out of moves
using trajectory = std::vector<tripoint_bub_ms>;

/**
 * Firing ranged weapon. This mode allows spending moves on aiming.
 */
auto mode_fire(avatar& you, aim_activity_actor& activity) -> trajectory;

/** Throwing item */
auto mode_throw(avatar& you, item& relevant, bool blind_throwing) -> trajectory;

/** Throwing a grabbed creature */
auto mode_throw_creature(avatar& you, const Creature& thrown_creature, int range) -> trajectory;

/** Throwing or shoving a grabbed vehicle */
auto mode_throw_vehicle(avatar& you, const tripoint_bub_ms& grabbed_part_pos, int range)
    -> trajectory;

/** Reach attacking */
auto mode_reach(avatar& you, item& weapon) -> trajectory;

/** Reach attacking */
auto mode_unarmed_reach(avatar& you) -> trajectory;

/** Manually firing vehicle turret */
auto mode_turret_manual(avatar& you, turret_data& turret) -> trajectory;

/** Selecting target for turrets (when using vehicle controls) */
auto mode_turrets(avatar& you, vehicle& veh, const std::vector<vehicle_part*>& turrets)
    -> trajectory;

/** Casting a spell */
auto mode_spell(avatar& you, spell& casting, bool no_fail, bool no_mana) -> trajectory;

/** Executing an AoE attack given by shape. */
auto mode_shaped(avatar& you, const shape_factory& shape_fac, aim_activity_actor& activity)
    -> trajectory;

} // namespace target_handler

auto range_with_even_chance_of_good_hit(int dispersion) -> int;

namespace ranged {

auto calculate_aim_cap(const Character& p, const tripoint_bub_ms& target) -> double;
/**
 * Common checks for gunmode (when firing a weapon / manually firing turret)
 * @param messages Used to store messages describing failed checks
 * @return True if all conditions are true
 */
auto gunmode_checks_common(
    avatar& you, const map& m, std::vector<std::string>& messages, const gun_mode& gmode) -> bool;

/**
 * Various checks for gunmode when firing a weapon
 * @param messages Used to store messages describing failed checks
 * @return True if all conditions are true
 */
auto gunmode_checks_weapon(
    avatar& you, const map& m, std::vector<std::string>& messages, const gun_mode& gmode) -> bool;

auto targetable_creatures(const Character& c, int range) -> std::vector<Creature*>;
auto targetable_creatures(const Character& c, int range, const turret_data& turret)
    -> std::vector<Creature*>;

auto burst_penalty(const Character& p, const item& gun, int gun_recoil) -> int;

/** How much dispersion does one point of target's dodge add when throwing at said target? */
auto throw_dispersion_per_dodge(const Character& c, bool add_encumbrance) -> int;
/** Dispersion of a thrown item, against a given target, taking into account whether or not the
 * throw was blind. */
auto throwing_dispersion(
    const Character& c, const item& to_throw, Creature* critter, bool is_blind_throw) -> int;
auto throw_cost(const Character& c, const item& to_throw) -> int;

/** Penalties potentially incurred by STR_DRAW weapons */
auto get_str_draw_penalty(const item& it, const Character& p) -> float;
auto str_draw_damage_modifier(const item& it, const Character& p) -> float;
auto str_draw_dispersion_modifier(const item& it, const Character& p) -> float;
auto str_draw_range_modifier(const item& it, const Character& p) -> float;

/** Returns shaped attack used by the gun+ammo, if set */
auto get_shape_factory(const item& gun) -> std::optional<shape_factory>;

/** Returns preview shape used by target UI, including shot pellet spread previews. */
auto get_target_shape_factory(const item& gun) -> std::optional<shape_factory>;

/** AoE attack, with area given by shape */
void execute_shaped_attack(
    const shape& sh, const projectile& proj, Creature& attacker, item* source_weapon,
    const vehicle* in_veh = nullptr);

auto expected_coverage(const shape& sh, const map& here, int bash_power)
    -> std::map<tripoint_bub_ms, double>;

void draw_cone_aoe(const tripoint_bub_ms& origin, const std::map<tripoint_bub_ms, double>& aoe);

void print_dmg_msg(
    Creature& target, Creature* source, const dealt_damage_instance& dealt_dam,
    double severity = 1.0);

/**
 * Prompts to select default ammo compatible with provided gun.
 */
void prompt_select_default_ammo_for(avatar& u, item& w);

/** Returns false if a gun misfires, jams, or has other problems, else returns true. */
auto handle_gun_damage(Character& shooter, item& it) -> bool;

/* Adjusts provided sight dispersion to account for character stats */
auto effective_dispersion(const Character& who, int dispersion) -> int;

/** Get weapon's dispersion value modified accoring to character stats */
auto get_weapon_dispersion(const Character& who, const item& obj) -> dispersion_sources;

/** Returns whether the character can effectively use a heavy/MOUNTED_GUN weapon */
auto can_use_heavy_weapon(const Character& who, const map& m, const tripoint_bub_ms& pos) -> bool;

struct aim_type {
    std::string name;
    std::string action;
    std::string help;
    bool has_threshold;
    int threshold;
};

/* Accessors for aspects of aim speed. */
auto get_aim_types(const Character& who, const item& gun) -> std::vector<aim_type>;
auto get_fastest_sight(const Character& who, const item& gun, double recoil) -> std::pair<int, int>;
auto get_most_accurate_sight(const Character& who, const item& gun) -> int;
auto aim_speed_skill_modifier(const Character& who, const skill_id& gun_skill) -> double;
auto aim_speed_dex_modifier(const Character& who) -> double;
auto aim_speed_encumbrance_modifier(const Character& who) -> double;
auto aim_multiplier_from_volume(const item& gun) -> double;

/** Calculates aim improvement per move spent aiming at a given @param recoil */
auto aim_per_move(const Character& who, const item& gun, double recoil) -> double;

/** Calculates if you're an 'amateur' with that weapon, which doubles your dispersion */
auto is_amateur(const Character& who, const item& gun) -> bool;

/** Calculates if you can point shoot and what the point shoot multiplier will be */
auto get_point_shoot_modifier(const Character& who, const item& gun) -> double;

/** Get maximum recoil penalty due to vehicle motion */
auto recoil_vehicle(const Character& who) -> double;

/** Current total maximum recoil penalty from all sources */
auto recoil_total(const Character& who) -> double;

/** How many moves does it take to aim gun to the target accuracy. */
auto gun_engagement_moves(
    const Character& who, const item& gun, int target = 0, int start = MAX_RECOIL) -> int;

/** Calculates time taken to fire gun */
auto time_to_attack(const Character& p, const item& firing, const item* loc) -> int;

void make_gun_sound_effect(const Character& who, bool burst, const item& gun);

/**
 * Fire wielded gun or auxiliary gunmod (ignoring any current mode)
 * @param who Character whose stats to use (must be wielding a gun)
 * @param target Where the first shot is aimed at (may vary for later shots)
 * @param shots Maximum number of shots to fire (less may be fired in some circumstances)
 * @return Number of shots actually fired
 */
auto fire_gun(Character& who, const tripoint_bub_ms& target, int shots = 1) -> int;

/**
 * Fire a gun or auxiliary gunmod (ignoring any current mode)
 * @param who Character whose stats to use
 * @param target Where the first shot is aimed at (may vary for later shots)
 * @param shots Maximum number of shots to fire (less may be fired in some circumstances)
 * @param gun Item to fire (which does not necessary have to be in the characters possession)
 * @return Number of shots actually fired
 */
auto fire_gun(
    Character& who, const tripoint_bub_ms& target, int shots, item& gun, item* ammo,
    const std::optional<tripoint_bub_ms>& shot_origin = std::nullopt) -> int;

/** Generates a projectile for throwing the item, used to show actual damage.*/
auto throw_damage_projectile(const item& it, const int skill, const int str) -> projectile;

/** Expected stamina cost for throwing a given item. */
auto throw_stamina_cost(const Character& thrower, const item& item) -> int;

/** Expected thrown damage with a given item, given the thrower's effective strength and skill. */
auto throw_damage(const item& it, const int skill, const int str) -> int;

/**
 * Execute a throw.
 * @param who Character whose stats to use
 * @param to_throw Item being thrown
 * @param blind_throw_from_pos Position of blind throw (if blind throwing)
 */
auto throw_item(
    Character& who, const tripoint_bub_ms& target, detached_ptr<item>&& to_throw,
    std::optional<tripoint_bub_ms> blind_throw_from_pos) -> dealt_projectile_attack;

} // namespace ranged
