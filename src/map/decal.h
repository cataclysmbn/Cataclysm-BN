#pragma once

#include "../coordinates.h"
#include "../enum_traits.h"
#include "../hsv_color.h"

#include <optional>
#include <string>
#include <vector>

class map;

/// Where a decal is drawn relative to the other things on its tile, from bottom to top.
enum class decal_layer : int {
    ground,          ///< On the terrain, below furniture.
    above_furniture, ///< Above furniture, graffiti and traps, below fields and items.
    above_items,     ///< Above fields and items, below vehicles.
    above_vehicles,  ///< Above vehicle parts, below creatures.
    above_all,       ///< Above everything on the map.
    num_layers
};

template <> struct enum_traits<decal_layer> {
    static constexpr decal_layer last = decal_layer::num_layers;
};

/// A purely cosmetic sprite that sits on a map tile. It has no effect on the game.
struct decal {
    /// Id of a tile in the active tileset (usually added with `mod_tileset`).
    std::string tile_id;
    decal_layer layer = decal_layer::ground;
    /// Shift from the tile, in the pixels of the tileset (like `sprite_offset_x`).
    point offset;
    /// Clockwise degrees, a multiple of 45.
    int rotation = 0;
    std::optional<RGBColor> tint;
};

/// Selects decals to remove. An unset member matches every value.
struct decal_filter {
    std::optional<std::string> tile_id;
    std::optional<decal_layer> layer;
};

/// Decals are saved with the submap as cosmetics, so they stay at their world position.
namespace decals {

/// Largest accepted offset on each axis, in either direction.
inline constexpr auto max_offset = 1024;

/// Returns false if nothing was added: the tile is not loaded, the id is empty, the layer is
/// out of range, the offset or rotation is not allowed, or the same decal is already there.
/// "Same" means equal in every member, so one sprite can be placed several times on a tile.
auto add(map& here, const tripoint_bub_ms& p, const decal& new_decal) -> bool;

/// Returns the number of removed decals.
auto remove(map& here, const tripoint_bub_ms& p, const decal_filter& filter) -> int;

/// All decals on the tile, by layer. Within a layer, the oldest comes first.
auto at(const map& here, const tripoint_bub_ms& p) -> std::vector<decal>;

/// Decals on one layer of the tile, oldest first.
auto on_layer(const map& here, const tripoint_bub_ms& p, decal_layer layer) -> std::vector<decal>;

} // namespace decals
