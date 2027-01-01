#pragma once

#include "activity_actor.h"
#include "coordinates.h"
#include "type_id.h"

#include <memory>
#include <optional>

class Character;
class JsonIn;
class JsonOut;
class player_activity;

/// What to do when stamina gets low while smashing.
enum class smash_low_stamina_choice : int {
    /// Ask the player.
    ask = 0,
    /// Rest until stamina is full, then keep smashing.
    rest = 1,
    /// Keep smashing without a rest.
    keep_smashing = 2,
    /// Stop smashing.
    stop = 3,
};

/// Smash furniture or terrain once per action until it is destroyed.
/// Stops when the target is destroyed, more hits cannot destroy it, the target is out of reach,
/// or the weapon shatters. A hostile in view interrupts it like other activities.
/// When stamina gets low, asks once whether to rest, keep smashing or stop,
/// and keeps that answer until the activity ends. A rest lasts until stamina is full;
/// if stamina is still low after a rest, smashing stops.
class smash_activity_actor: public activity_actor {
public:
    explicit smash_activity_actor(const tripoint_abs_ms& target): target(target) {}

    auto get_type() const -> activity_id override { return activity_id("ACT_SMASH"); }

    auto start(player_activity& act, Character& who) -> void override;
    auto do_turn(player_activity& act, Character& who) -> void override;
    auto finish(player_activity& act, Character& who) -> void override;

    auto serialize(JsonOut& jsout) const -> void override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    /// Answer used instead of the low stamina menu. Tests set it, because a menu needs a player.
    std::optional<smash_low_stamina_choice> preset_choice; // NOLINT(cata-serialize)

private:
    tripoint_abs_ms target;
    smash_low_stamina_choice stamina_choice = smash_low_stamina_choice::ask;
    /// The last turn started a rest. Low stamina right after a rest stops smashing.
    bool rested = false;

    /// Choice to apply now that stamina is low: the remembered one, or a new answer.
    auto low_stamina_choice() -> smash_low_stamina_choice;
};
