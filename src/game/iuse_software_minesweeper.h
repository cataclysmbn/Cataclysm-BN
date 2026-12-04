#pragma once

#include "math/point.h"

#include <map>

namespace catacurses {
class window;
} // namespace catacurses

class minesweeper_game {
private:
    auto check_win() -> bool;
    void new_level();
    point max;
    point min;
    point level;
    point offset;
    int iBombs = 0;

    std::map<int, std::map<int, int>> mLevel;
    static constexpr int bomb = -1;

    enum reveal { unknown, flag, seen };

    std::map<int, std::map<int, reveal>> mLevelReveal;

public:
    auto start_game() -> int;
    minesweeper_game();
};
