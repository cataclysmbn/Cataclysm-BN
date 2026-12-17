#pragma once

#include "calendar.h"
#include "coordinates.h"
#include "game/bodypart.h"
#include "game_constants.h"
#include "options_helpers.h"
#include "type_id.h"
#include "units_temperature.h"

#include <expected>
#include <map>
#include <string>

enum class wait_scene : int {
    /// Daylight field with nothing near the avatar.
    field,
    /// Field with two-storey brick houses on both sides of the street and 12 cows.
    town,
    /// Field with a fireplace next to the avatar, lit with a splinter and fed from 30 2x4s.
    fireplace,
    /// Field with a row of 24 hay bales 24 tiles south of the avatar. The first 12 bales lie in one
    /// submap and the other 12 in the next one. The 10th bale burns.
    hay_fire,
};

/// Fire tile and firewood pile of the fireplace scene, relative to the avatar.
inline const auto fireplace_fire = tripoint_rel_ms(1, 0, 0);
inline const auto fireplace_pile = tripoint_rel_ms(0, 1, 0);
/// West end of the hay row of the hay fire scene, relative to the avatar.
inline const auto hay_row_start = tripoint_rel_ms(-6, 24, 0);
inline constexpr auto hay_row_length = 24;

/// Options that let the skip window run in a test map. Keep an instance alive during the wait.
struct skip_window_options {
    override_option no_autosave{"AUTOSAVE", "false"};
    override_option
        normal_bubble_size{"REALITY_BUBBLE_SIZE", std::to_string(g_reality_bubble_size)};
    override_option no_mobile_bubble{"ACTIVITY_MOBILE_BUBBLE_SIZE", "0"};
    override_option no_idle_bubble{"ACTIVITY_IDLE_BUBBLE_SIZE", "0"};
    override_option no_underground_bubble{"UNDERGROUND_BUBBLE_SIZE", "0"};
    override_option no_vehicle_bubble{"VEHICLE_BUBBLE_SIZE", "0"};
    override_option no_combat_bubble{"COMBAT_BUBBLE_SIZE", "0"};
};

/// Avatar and calendar state after a wait.
struct wait_end_state {
    int stored_kcal = 0;
    int thirst = 0;
    int fatigue = 0;
    int stamina = 0;
    std::map<bodypart_str_id, units::temperature> body_temperature;
    int morale = 0;
    /// Remaining duration per effect, keyed by "effect_id:body_part".
    std::map<std::string, time_duration> effect_durations;
    time_point turn;
    int do_turn_calls = 0;
    /// Calendar turns of one tick when the wait ended.
    int tick_turns = 0;
};

/// Clears the game state and sets up @p scene at noon of the first day, 18 C, clear weather.
auto setup_wait_scene(wait_scene scene) -> void;

/// Sets @p weather and @p temperature and keeps them for 3 hours: no weather update replaces them.
auto hold_weather(const weather_type_id& weather, units::temperature temperature) -> void;

/// Runs the activity of the avatar through game::do_turn until it ends, as the game loop does, so
/// the skip window runs. Stops 1 minute after @p limit if the activity has not ended. Fails with a
/// message when the avatar dies.
auto run_activity(const time_duration& limit) -> std::expected<wait_end_state, std::string>;

/// Waits @p duration through ACT_WAIT and game::do_turn, as the wait menu does, so the skip
/// window runs. Fails with a message when the avatar dies or the wait ends early.
auto wait_through_activity(const time_duration& duration)
    -> std::expected<wait_end_state, std::string>;

/// Places a locked safe east of the avatar and starts ACT_CRACKING on it for @p duration.
auto start_cracking(const time_duration& duration) -> void;

/// Places rock west of the avatar and starts ACT_PICKAXE on it for twice @p duration, with an
/// autowalk target on the rock, as auto mining does. The activity outlasts @p duration, so the
/// avatar needs no tool.
auto start_auto_mining(const time_duration& duration) -> void;
