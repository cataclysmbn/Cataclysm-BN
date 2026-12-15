#include "monster_evolution/monster_evolution.h"

#include "catalua_hooks.h"
#include "catalua_sol.h"
#include "debug.h"
#include "monster.h"
#include "mtype.h"

#include <algorithm>
#include <atomic>

namespace {

// Atomic because monster group spawns read it during map generation.
auto offset_days = std::atomic<int>{0};

} // namespace

namespace monster_evolution {

auto day_offset() -> int { return offset_days.load(); }

auto set_day_offset(const int days) -> void {
    offset_days.store(std::clamp(days, -max_day_offset, max_day_offset));
}

auto now() -> time_point {
    const auto first_turn = time_point(calendar::start_of_cataclysm) + 1_turns;
    return std::max(calendar::turn + time_duration::from_days(day_offset()),
                    std::min(calendar::turn, first_turn));
}

auto today() -> int { return to_days<int>(now() - calendar::turn_zero); }

auto upgrade_day(const mtype& type) -> int {
    return type.age_grow > 0 ? to_days<int>(calendar::turn - calendar::turn_zero) : today();
}

auto run_try_evolve_hooks(monster& who, const mtype_id& into) -> std::optional<mtype_id> {
    if (!cata::has_hooks("on_monster_try_evolve")) { return into; }

    const auto results = cata::run_hooks(
        "on_monster_try_evolve",
        [&](sol::table& params) {
            params["monster"] = &who;
            params["from"] = who.type->id;
            params["into"] = into;
        },
        {.exit_early = true});
    if (!results.get_or("allowed", true)) { return std::nullopt; }

    const auto replacement = results.get<sol::object>("into");
    if (!replacement.valid() || replacement == sol::lua_nil) { return into; }
    if (!replacement.is<mtype_id>() || !replacement.as<mtype_id>().is_valid()
        || replacement.as<mtype_id>().is_null()) {
        debugmsg("on_monster_try_evolve: `into` is not a valid MonsterTypeId, using %s",
                 into.str());
        return into;
    }
    return replacement.as<mtype_id>();
}

} // namespace monster_evolution
