#pragma once

#include "active_tile_data.h"
#include "type_id.h"

#include <string>

/// Grid generator furniture whose output follows the local wind, like a vehicle wind turbine.
class wind_tile: public active_tile_data {
public:
    /// Rated power in W per unit of local wind speed; same unit as a vehicle part's `epower`.
    int power = 0;

    auto update_internal(time_point to, const tripoint_abs_ms& p, distribution_grid& grid)
        -> void override;
    auto clone() const -> active_tile_data* override;
    auto get_type() const -> const std::string& override;
    auto store(JsonOut& jsout) const -> void override;
    auto load(JsonObject& jo) -> void override;

    /// Current output in W of this turbine at @p p in dimension @p dim.
    auto get_power_w(const tripoint_abs_ms& p, const dimension_id& dim) const -> int;
};
