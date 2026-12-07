#include "horde_spawning.h"

namespace {

std::optional<time_point> suppressed_until;
constexpr time_duration suppression_duration = 10_minutes;

} // namespace

namespace horde_spawning {

auto on_bubble_resized() -> void { suppressed_until = calendar::turn + suppression_duration; }

auto suppressed() -> bool {
    return suppressed_until.has_value() && calendar::turn < *suppressed_until;
}

auto set_suppressed_until(const std::optional<time_point>& until) -> void {
    suppressed_until = until;
}

} // namespace horde_spawning
