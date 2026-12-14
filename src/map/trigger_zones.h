#pragma once

#include "coordinates.h"
#include "cuboid_rectangle.h"
#include "type_id.h"

#include <expected>
#include <optional>
#include <string>
#include <vector>

class Character;
class character_id;
class JsonIn;
class JsonOut;
class world;

/// The part of a JSON trigger zone that lies on one submap.
/// A zone that spans several submaps has one part on each. The parts are owned by the submap, so
/// they rotate and are saved with the terrain they were placed on.
struct trigger_zone_part {
    std::string id;
    inclusive_rectangle<point_sm_ms> area;

    auto operator==(const trigger_zone_part& other) const -> bool;
    /// The same part after the submap turned clockwise by @p turns quarter turns.
    auto rotated(int turns) const -> trigger_zone_part;

    auto serialize(JsonOut& jsout) const -> void;
    auto deserialize(JsonIn& jsin) -> void;
};

/// A trigger zone that was added from Lua. Its position is absolute and does not rotate.
struct lua_trigger_zone {
    std::string id;
    /// Key in `game.trigger_zone_functions`. Several zones can share one.
    std::string callback_id;
    dimension_id dimension;
    /// North-west corner.
    tripoint_abs_ms pos;
    int width = 1;
    int height = 1;

    auto contains(const tripoint_abs_ms& p) const -> bool;

    auto serialize(JsonOut& jsout) const -> void;
    auto deserialize(JsonIn& jsin) -> void;
};

/// Areas that run Lua callbacks when a character enters or leaves them.
/// Not related to the zones of @ref zone_manager, which manage items and NPC jobs.
namespace trigger_zones {

/// What Lua gets. Only names the zone, so that it stays valid when the zone is removed.
struct handle {
    std::string id;
};

/// Remembers that mapgen JSON defines @p id. Can be called from several threads.
auto register_json_id(const std::string& id) -> void;
auto is_json_id(const std::string& id) -> bool;
auto clear_json_ids() -> void;

/// Fails if the id is taken, or if the zone is not valid.
auto add(const lua_trigger_zone& zone) -> std::expected<void, std::string>;
/// Fails if there is no such zone, or if it is defined in JSON. Does not run `on_character_exit`.
auto remove(const std::string& id) -> std::expected<void, std::string>;
/// Removes the zones that Lua added in a dimension, for when that dimension is deleted.
auto remove_dimension(const dimension_id& dimension) -> void;
/// The zone added from Lua with this id, or nullptr.
auto find(const std::string& id) -> const lua_trigger_zone*;
/// True if JSON defines the id or if Lua added it.
auto exists(const std::string& id) -> bool;
/// Key in `game.trigger_zone_functions` for this zone.
auto callback_id(const std::string& id) -> std::string;

struct position {
    dimension_id dimension;
    tripoint_abs_ms pos;
};

/// Sorted ids of all zones at a position. Empty optional if the map there is not loaded.
auto ids_at(const position& where) -> std::optional<std::vector<std::string>>;
/// Whether a zone covers a position. Empty optional if it is a JSON zone and the map there is not
/// loaded.
auto contains(const std::string& id, const position& where) -> std::optional<bool>;

/// Runs the exit and enter callbacks for the zones that @p who left or entered since the last call.
/// Callbacks can move or kill characters, so do not call this in the middle of a movement.
/// Skips characters outside of the current dimension, as the Lua functions only work in that one.
auto update_character(Character& who) -> void;
/// Calls @ref update_character for the avatar and all NPCs on simulated submaps.
auto update_all_characters() -> void;

/// Forgets in which zones a character was, for when it dies.
auto forget_character(const character_id& who) -> void;

/// Forgets the zones added from Lua and who is in which zone.
auto reset() -> void;
auto save(const world& active_world) -> bool;
/// Replaces the current state. A missing file is not an error, as older saves do not have it.
auto load(const world& active_world) -> void;

auto serialize(JsonOut& jsout) -> void;
auto deserialize(JsonIn& jsin) -> void;

} // namespace trigger_zones
