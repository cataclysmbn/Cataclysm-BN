#pragma once

class Character;

struct stat_mod {
    int strength = 0;
    int dexterity = 0;
    int intelligence = 0;
    int perception = 0;

    int speed = 0;
};

namespace character_effects {

/** Returns the effect of pain on stats */
auto get_pain_penalty(const Character& ch) -> stat_mod;

/** Returns the penalty to speed from starvation */
auto get_kcal_speed_penalty(float kcal_percent) -> int;

/** Returns the penalty to speed from thirst */
auto get_thirst_speed_penalty(int thirst) -> int;

/** Calculates character's morale cap due to fatigue */
auto calc_morale_fatigue_cap(int fatigue) -> int;

/** Returns the modifier value used for vomiting effects */
auto vomit_mod(const Character& ch) -> double;

/** Returns a value used when attempting to convince NPC's of something */
auto talk_skill(const Character& ch) -> int;

/** Returns a value used when attempting to intimidate NPC's */
auto intimidation(const Character& ch) -> int;

/** Uses morale, pain and fatigue to return the player's focus target goto value */
auto calc_focus_equilibrium(const Character& who) -> int;

/** Calculates actual focus gain/loss value from focus equilibrium*/
auto calc_focus_change(const Character& who) -> int;

} // namespace character_effects
