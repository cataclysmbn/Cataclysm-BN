#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <string>

struct input_event;

/// Records a session that starts from a saved world, and plays it back in curses or tiles.
///
/// A replay is a directory. `world/` and `config/` are copies taken before the world loads.
/// `replay.jsonl` has a header, then each input and each value the game read from outside its
/// state. Each input also has the turn and the next value of the main RNG. Playback compares them,
/// and stops at the first input where the game is different from the recording.
namespace replay {

/// Copies `world` and the configuration into `dir`, and opens `dir/replay.jsonl`. The recording
/// begins at `start()`. Fails when `world` is empty or missing, or when `dir` exists or is inside
/// the world or config directory. Removes `dir` when a copy fails.
auto record_to(const std::filesystem::path& dir, const std::string& world)
    -> std::expected<void, std::string>;
/// Copies `dir/world` and `dir/config` to a new `dir/play/`, and moves the save, config, memorial
/// and graveyard paths there. Playback begins at `start()`. Gives the world to load.
auto play_from(const std::filesystem::path& dir) -> std::expected<std::string, std::string>;
/// During playback, sets the terminal options to the recorded size, without fullscreen or
/// scaling. Call after the options load.
auto apply_terminal_size() -> void;
/// Begins the recording or playback: writes the header, seeds the RNG and moves map lighting to
/// the CPU. Call just before the world loads.
auto start() -> void;
/// Ends the recording or the playback, and gives map lighting back to the option.
auto stop() -> void;
/// Runs `ask` with recording and playback off, so that its keys are read live.
auto paused(const std::function<auto()->void>& ask) -> void;
/// Whether a session is being recorded or played.
auto active() -> bool;
/// Records the input that `read_client` gives, or gives the recorded input.
auto input(const std::function<auto()->input_event>& read_client) -> input_event;
/// Records a value the game read from outside its state, or gives the recorded value. Call it at
/// the same points in every client. A call that only one client makes stops playback.
auto value(int measured) -> int;

} // namespace replay
