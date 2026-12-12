#pragma once

#include "calendar.h"
#include "type_id.h"

#include <optional>

class monster;
struct mtype;

/// The evolution clock and the Lua hook of monster evolution.
///
/// The clock is the calendar shifted by a number of days that Lua can change. It drives
/// monster upgrades and the time limits of monster groups. Animal growth (`age_grow`),
/// food rot, weather and everything else stay on the calendar.
namespace monster_evolution {

/// Largest shift in either direction. It bounds the catch-up loop of `monster::try_upgrade`
/// and keeps the shifted time inside the `int` range of turns.
constexpr auto max_day_offset = 3650;

auto day_offset() -> int;
/// Values outside +/- `max_day_offset` are clamped.
auto set_day_offset(int days) -> void;

/// The calendar turn shifted by the offset. A negative offset never moves it back past the
/// first turn of the cataclysm, so that groups without a start time can still spawn.
auto now() -> time_point;
/// Day number of `now()`, comparable with `monster::get_upgrade_time`.
auto today() -> int;

/// Today on the clock that times the upgrades of @p type: growth (`age_grow`) counts calendar
/// days, evolution counts days of the evolution clock.
auto upgrade_day(const mtype& type) -> int;

/// Runs `on_monster_try_evolve` before @p who turns into @p into.
/// Returns the type to turn into, or std::nullopt when a hook denies the evolution.
auto run_try_evolve_hooks(monster& who, const mtype_id& into) -> std::optional<mtype_id>;

} // namespace monster_evolution
