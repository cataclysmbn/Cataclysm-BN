#pragma once

#include "math/coordinates.h"
#include "platform/cursesdef.h"

#include <memory>

class ui_adaptor;

class live_view {
public:
    live_view();
    ~live_view();

    void init();
    void show(const tripoint_bub_ms& p);
    auto is_enabled() -> bool;
    void hide();

private:
    tripoint_bub_ms mouse_position;

    catacurses::window win;
    std::unique_ptr<ui_adaptor> ui;
};
