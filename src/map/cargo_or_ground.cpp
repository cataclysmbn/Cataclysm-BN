#include "cargo_or_ground.h"

#include "debug.h"
#include "item.h"
#include "map.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vpart_position.h"

auto put_in_cargo_or_ground(const tripoint_bub_ms& pos, detached_ptr<item>&& it)
    -> cargo_or_ground_result {
    if (!it) { return {}; }
    auto& here = get_map();
    const auto count = it->count();
    if (const auto vp = here.veh_at(pos).part_with_feature(VPFLAG_CARGO, true)) {
        it = vp->vehicle().add_item(static_cast<int>(vp->part_index()), std::move(it));
    }
    const auto in_cargo = count - (it ? it->count() : 0);
    const auto lost = here.add_item_or_charges(pos, std::move(it));
    if (lost) { debugmsg("Could not place %s near %s", lost->tname(), pos.to_string()); }
    return {.in_cargo = in_cargo, .on_ground = count - in_cargo - (lost ? lost->count() : 0)};
}
