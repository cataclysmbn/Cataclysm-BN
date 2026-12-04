#pragma once

#include "catalua/catalua_sol_fwd.h"

#include <string>

namespace cata {

auto make_readonly_table(sol::state_view& lua, sol::table read_from) -> sol::table;
auto make_readonly_table(sol::state_view& lua, sol::table read_from, const std::string& error_msg)
    -> sol::table;

} // namespace cata
