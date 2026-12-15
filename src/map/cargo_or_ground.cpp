#include "cargo_or_ground.h"

#include "debug.h"
#include "item.h"
#include "map.h"
#include "math/line.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vpart_position.h"

#include <vector>

auto put_in_cargo_or_ground(const tripoint_bub_ms& pos, detached_ptr<item>&& it)
    -> cargo_or_ground_result {
    if (!it) { return {}; }
    auto& here = get_map();
    const auto count = it->count();
    const auto vp_here = here.veh_at(pos);
    auto tiles = std::vector{pos};
    // Items fall from a tile with no floor, such as the aisle of a flying airship.
    // Use the cargo parts of the same vehicle on adjacent tiles before you put items on the ground.
    if (vp_here && !here.has_floor(pos)) { tiles = closest_points_first(pos, 1); }
    for (const auto& p : tiles) {
        const auto vp = here.veh_at(p).part_with_feature(VPFLAG_CARGO, true);
        if (it && vp && &vp->vehicle() == &vp_here->vehicle()) {
            it = vp->vehicle().add_item(static_cast<int>(vp->part_index()), std::move(it));
        }
    }
    const auto in_cargo = count - (it ? it->count() : 0);
    const auto lost = here.add_item_or_charges(pos, std::move(it));
    if (lost) { debugmsg("Could not place %s near %s", lost->tname(), pos.to_string()); }
    return {.in_cargo = in_cargo, .on_ground = count - in_cargo - (lost ? lost->count() : 0)};
}
