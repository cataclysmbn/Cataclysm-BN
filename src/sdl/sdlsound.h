#pragma once

#include <string>

/// True when the game was built with sound support (SOUND=ON). Without it, the functions below do
/// nothing.
auto sound_supported() -> bool;
/**
 * Attempt to initialize an audio device.  Returns false if initialization fails.
 */
auto init_sound() -> bool;
void shutdown_sound();
void play_music(const std::string& playlist);
void stop_music();
void update_volumes();
void load_soundset();
