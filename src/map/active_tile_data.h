#pragma once

#include "game/calendar.h"
#include "math/coordinates.h"

#include <string>

class JsonObject;
class JsonOut;
class distribution_grid;
class mapbuffer;

class active_tile_data {
public:
    static auto create(const std::string& id) -> active_tile_data*;

private:
    time_point last_updated;

protected:
    /**
     * @param to the time to update to
     * @param p absolute map coordinates (@ref map::getabs) of the tile being updated
     * @param grid distribution grid being updated, containing the tile being updated
     */
    virtual void update_internal(
        time_point to, const tripoint_abs_ms& p, distribution_grid& grid) = 0;

public:
    void update(time_point to, const tripoint_abs_ms& p, distribution_grid& grid) {
        update_internal(to, p, grid);
        last_updated = to;
    }

    auto get_last_updated() -> time_point { return last_updated; }
    void set_last_updated(time_point t) { last_updated = t; }

    void serialize(JsonOut& jsout) const;
    void deserialize(JsonIn& jsin);

    virtual ~active_tile_data();
    virtual auto clone() const -> active_tile_data* = 0;
    virtual auto get_type() const -> const std::string& = 0;

    virtual void store(JsonOut& jsout) const = 0;
    virtual void load(JsonObject& jo) = 0;
};

// TODO: Better place for this
namespace active_tiles {

// TODO: Don't return a raw pointer
template <typename T = active_tile_data> auto furn_at(const tripoint_abs_ms& pos) -> T*;

/// Dimension-explicit overload: looks up the submap in @p buffer
/// instead of using get_map().get_bound_dimension().
template <typename T = active_tile_data>
auto furn_at(const tripoint_abs_ms& pos, mapbuffer& buffer) -> T*;

} // namespace active_tiles
