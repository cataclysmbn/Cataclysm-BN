#pragma once

class avatar;
class item;

namespace ranged {

/// Limits for aim_until_ready, taken from the chosen aim mode and the target.
struct aim_until_ready_options {
    const item& relevant;
    int threshold;
    int sight_dispersion;
    double min_recoil;
};

/// True when recoil is at or under the aim mode threshold, or when more aim cannot lower it.
auto aim_is_ready(const avatar& you, const aim_until_ready_options& opts) -> bool;

/// Spends moves on aiming until aim_is_ready.
auto aim_until_ready(avatar& you, const aim_until_ready_options& opts) -> void;

} // namespace ranged
