#pragma once

#include "utils/type_id.h"

class Character;

namespace detail {
enum class mutations_ui_cmd {
    exit,
    activate,
    deactivate,
};

struct mutations_ui_result {
    mutations_ui_cmd cmd;
    trait_id mut;
};

auto show_mutations_ui_internal(Character& who) -> mutations_ui_result;

} // namespace detail

void show_mutations_ui(Character& who);
