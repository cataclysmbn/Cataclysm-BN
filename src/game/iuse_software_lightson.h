#pragma once

#include "math/point.h"
#include "platform/cursesdef.h"

#include <vector>

class lightson_game {
private:
    catacurses::window w_border;
    catacurses::window w;
    // rows, columns
    point level_size;
    std::vector<bool> level;
    std::vector<point> change_coords;
    // row, column
    point position;
    bool win;

    void new_level();
    void reset_level();
    void generate_change_coords(int changes);
    void draw_level();
    auto check_win() -> bool;
    void toggle_lights();
    void toggle_lights_at(point pt);
    auto get_value_at(point pt) -> bool;
    void set_value_at(point pt, bool value);
    void toggle_value_at(point pt);

public:
    auto start_game() -> int;
    lightson_game() = default;
};
