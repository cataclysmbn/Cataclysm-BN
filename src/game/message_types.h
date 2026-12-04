#pragma once

#include "character/creature.h"

#include <string>
#include <utility>
#include <vector>

// Returns pairs of message log type id and untranslated name
auto msg_type_and_names() -> const std::vector<std::pair<game_message_type, const char*>>&;

// Get message type from translated name, returns true if name is a valid translated name
auto msg_type_from_name(game_message_type& type, const std::string& name) -> bool;
