#include "utils/success_chance.h"

#include "math/rng.h"

#include <algorithm>

namespace success_chance {

auto hacker::up(const int lo, const int hi) const -> int {
    return best ? std::max(lo, hi) : rng(lo, hi);
}

auto hacker::down(const int lo, const int hi) const -> int {
    return best ? std::min(lo, hi) : rng(lo, hi);
}

auto hacker::dice_up(const int n, const int sides) const -> int {
    return best ? std::max(0, n) * std::max(1, sides) : dice(n, sides);
}

auto computer_hack(const hacker& h, const int security) -> bool {
    auto roll = h.computer;
    ///\EFFECT_INT <8 randomly penalizes hack attempts, 50% of the time
    if (h.intelligence < 8 && !h.best && one_in(2)) {
        roll -= rng(0, 8 - h.intelligence);
        ///\EFFECT_INT >8 randomly benefits hack attempts, 33% of the time
    } else if (h.intelligence > 8 && (h.best || one_in(3))) {
        roll += h.up(0, h.intelligence - 8);
    }
    ///\EFFECT_COMPUTER increases chance of successful hack attempt, vs Security level
    return h.dice_up(roll, 6) >= (h.best ? std::max(0, security) : dice(security, 6));
}

auto robot_override(const hacker& h, const robot_target robot) -> float {
    /// @EFFECT_INT increases chance of successful robot reprogramming, vs difficulty
    /// @EFFECT_COMPUTER increases chance of successful robot reprogramming, vs difficulty
    const auto skill = static_cast<float>(h.up(2, h.intelligence) + h.computer);
    // rideable mechs are not hostile, they have no AI, they do not resist control as much.
    return robot.mech ? skill - h.down(1, 11) : h.computer - 3 * robot.difficulty / skill;
}

auto vehicle_hack(const hacker& h) -> int {
    /// @EFFECT_INT increases chance of bypassing vehicle security system
    /// @EFFECT_COMPUTER increases chance of bypassing vehicle security system
    return h.dice_up(h.computer + 2, h.intelligence) - 50;
}

auto decrypt_memory_card(const hacker& h) -> int {
    /// @EFFECT_INT increases chance of safely decrypting memory card
    /// @EFFECT_COMPUTER increases chance of safely decrypting memory card
    return h.computer * h.up(1, h.computer) * h.up(1, h.intelligence) - h.down(30, 80);
}

auto fish_trap(const fish_trap_setup trap) -> int {
    return -250 + 15 * trap.spot + trap.bait * (trap.survival + 2 * trap.spot);
}

auto hotwire_possible(const hotwire_state car) -> bool {
    return car.mechanics > 0 || car.alarm_on || car.security;
}

} // namespace success_chance
