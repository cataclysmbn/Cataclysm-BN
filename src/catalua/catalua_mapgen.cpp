#include "catalua/catalua_mapgen.h"

#include "catalua/catalua.h"
#include "catalua/catalua_impl.h"
#include "character/player.h"
#include "game/game.h"
#include "game/init.h"
#include "mapgen/mapgen_constructor.h"
#include "mapgen/mapgendata.h"
#include "sol/sol.hpp"
#include "utils/profile.h"
#include "utils/thread_pool.h"

#include <cassert>

mapgen_function_lua::mapgen_function_lua(const std::string& func, int weight)
    : mapgen_function(weight) {
    sol::state& lua = DynamicDataLoader::get_instance().lua->lua;
    sol::object ref = lua.globals()["game"]["mapgen_functions"][func];
    if (ref.get_type() == sol::type::function) {
        auto luafunc = ref.as<sol::function>();
        generate_func = std::move(luafunc);
    }
}

void mapgen_function_lua::generate(mapgendata& dat) {
    ZoneScopedN("mapgen_lua_generate");
    // Lua mapgen must always run on the main thread.
    assert(!is_pool_worker_thread());
    if (generate_func.valid()) {
        sol::protected_function_result res = generate_func(&dat, &dat.m);
        check_func_result(res);
    }
}
