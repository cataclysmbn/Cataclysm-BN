#pragma once

#include "generic_readers.h"
#include "type_id.h"

#include <map>
#include <string>
#include <vector>

const std::vector<std::pair<std::string, int>> magic_move_duration_units = {{
    {"moves", 1},
    {"move", 1},
    {"turns", to_moves<int>(1_turns)},
    {"turn", to_moves<int>(1_turns)},
    {"t", to_moves<int>(1_turns)},
    {"seconds", to_moves<int>(1_seconds)},
    {"second", to_moves<int>(1_seconds)},
    {"s", to_moves<int>(1_seconds)},
    {"minutes", to_moves<int>(1_minutes)},
    {"minute", to_moves<int>(1_minutes)},
    {"m", to_moves<int>(1_minutes)},
    {"hours", to_moves<int>(1_hours)},
    {"hour", to_moves<int>(1_hours)},
    {"h", to_moves<int>(1_hours)},
    {"days", to_moves<int>(1_days)},
    {"day", to_moves<int>(1_days)},
    {"d", to_moves<int>(1_days)},
    {"weeks", to_moves<int>(7_days)},
    {"week", to_moves<int>(7_days)},
    {"w", to_moves<int>(7_days)},
}};

class magic_time_reader: public unit_reader<int, true> {
public:
    magic_time_reader(): unit_reader(magic_move_duration_units, 1) {};
};
