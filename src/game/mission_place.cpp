#include "game/mission.h" // IWYU pragma: associated
#include "math/coordinates.h"
#include "overmap/overmap.h"
#include "overmap/overmapbuffer.h"

// Input position is in global overmap terrain coordinates!
auto mission_place::near_town(const tripoint_abs_omt& pos_omt) -> bool {
    const tripoint_abs_sm pos_sm = project_to<coords::sm>(pos_omt);
    const auto cref = get_primary_overmapbuffer().closest_city(pos_sm);
    if (!cref) {
        return false; // no nearby city at all.
    }
    // distance was calculated in submap coordinates
    return cref.distance / 2 - cref.city->size <= 40;
}
