#pragma once

#include <string>

/// Creature value that names the tile to draw in place of the creature's own sprite.
/// It is a normal creature value, so it is saved with the creature.
inline const auto sprite_override_key = std::string("sprite_override");
