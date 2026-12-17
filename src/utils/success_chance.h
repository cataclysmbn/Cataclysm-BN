#pragma once

/// Skill check rolls shared by the checks and by the warnings shown before them.
/// Set `best` to get the best roll for the player.
/// If a check fails with `best` set, the player can never pass it.
namespace success_chance {

/// The skills of the player who makes a computer, robot or vehicle check.
struct hacker {
    /// Computer skill level.
    int computer = 0;
    /// Intelligence stat.
    int intelligence = 0;
    /// Roll the best result for the player instead of a random one.
    bool best = false;
    /// Returns a number from `lo` to `hi`. With `best`, returns the larger one. Higher is better
    /// for the player.
    auto up(int lo, int hi) const -> int;
    /// Returns a number from `lo` to `hi`. With `best`, returns the smaller one. Lower is better
    /// for the player.
    auto down(int lo, int hi) const -> int;
    /// Returns the sum of `n` dice with `sides` sides. With `best`, returns the largest possible
    /// sum.
    auto dice_up(int n, int sides) const -> int;
};

/// The robot that the player tries to override.
struct robot_target {
    /// Difficulty of the robot monster type.
    int difficulty = 0;
    /// True for a rideable mech. A mech is easier to override.
    bool mech = false;
};

/// The fish trap and the water around it.
struct fish_trap_setup {
    /// Fishing spot quality from 0 to 5. At 0, the player cannot fish.
    int spot = 0;
    /// Charges of bait in the trap.
    int bait = 0;
    /// Survival skill level.
    int survival = 0;
};

/// The lock state of a vehicle that the player tries to unlock without a key.
struct hotwire_state {
    /// Mechanics skill level.
    int mechanics = 0;
    /// True if the vehicle alarm is on.
    bool alarm_on = false;
    /// True if the vehicle has a working security system.
    bool security = false;
};

/// Returns true if the hack works. Add the alerts of the computer to `security` first.
/// With `best` set, a false result means the player can never bypass this security.
auto computer_hack(const hacker& h, int security) -> bool;
/// Returns a score for the override. At 0 or more, the robot becomes friendly.
/// From -2 to just below 0, the robot short circuits and can still become friendly.
/// With `best` set, a score below -2 means the player can never override the robot.
auto robot_override(const hacker& h, robot_target robot) -> float;
/// Returns a score for the vehicle hack. At 0 or more, the security system is bypassed.
/// Below -20, the alarm turns on. At 20 or more, the player bypasses it at once.
/// With `best` set, a score below 0 means the player can never bypass it.
auto vehicle_hack(const hacker& h) -> int;
/// Returns a score for the memory card decrypt. Above 0, the card is decrypted.
/// At -10 or below, a failed try can erase the card. With `best` set, a score of 0 or less means
/// the player can never decrypt it.
auto decrypt_memory_card(const hacker& h) -> int;
/// Returns a score for the fish trap. Below 0, the trap never catches a fish.
/// From 0 to 49, the trap catches 0 to 1 fish. From 50 to 99, it catches 0 to 2.
/// From 100 to 199, it catches 1 to 2. At 200 or more, it catches 2 to 4.
auto fish_trap(fish_trap_setup trap) -> int;
/// Returns true if the player can unlock the car in some number of tries.
/// At mechanics 1 or more, the player unlocks the car with the best hotwire roll.
/// With the alarm on, the player unlocks the car by elimination after a fail.
/// With working security, the player turns the alarm on with a fail and then unlocks by
/// elimination.
auto hotwire_possible(hotwire_state car) -> bool;

} // namespace success_chance
