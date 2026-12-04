#pragma once
#ifndef CATA_SRC_CHARACTER_STATE_PROVIDER_H
#    define CATA_SRC_CHARACTER_STATE_PROVIDER_H

#    include <optional>
#    include <string>
#    include <vector>

class Character;

/**
 * Returns the active state for a modifier group.
 * Supported: "movement_mode" (walk/run/crouch), "downed", "lying_down",
 *            "activity", "body_size" (tiny/small/normal/large/huge).
 */
auto get_character_state_for_group(const Character& ch, const std::string& group_id)
    -> std::optional<std::string>;

/** Returns list of supported modifier group IDs. */
auto get_supported_modifier_groups() -> std::vector<std::string>;

#endif // CATA_SRC_CHARACTER_STATE_PROVIDER_H
