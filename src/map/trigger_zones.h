#pragma once

#include "coordinates.h"
#include "cuboid_rectangle.h"
#include "type_id.h"

#include <expected>
#include <optional>
#include <string>
#include <vector>

class Character;
class JsonIn;
class JsonObject;
class JsonOut;

/// What a trigger zone does. Defined in JSON, placed by mapgen or Lua.
class trigger_zone_type {
public:
    trigger_zone_id id;
    bool was_loaded = false;

    /// "lua:NAME" runs `game.trigger_zone_functions["NAME"]`. Empty if nothing runs.
    std::string on_character_enter;
    std::string on_character_exit;

    auto load(const JsonObject& jo, const std::string& src) -> void;
    auto check() const -> void;
};

/// The part of a trigger zone that lies on one submap.
/// A zone that spans several submaps has one part on each. The parts are owned by the submap, so
/// they rotate and are saved with the terrain they were placed on.
struct trigger_zone_part {
    trigger_zone_id id;
    inclusive_rectangle<point_sm_ms> area;

    auto operator==(const trigger_zone_part& other) const -> bool;
    /// The same part after the submap turned clockwise by @p turns quarter turns.
    auto rotated(int turns) const -> trigger_zone_part;

    auto serialize(JsonOut& jsout) const -> void;
    auto deserialize(JsonIn& jsin) -> void;
};

/// Areas that run Lua callbacks when a character enters or leaves them.
/// Not related to the zones of @ref zone_manager, which manage items and NPC jobs.
namespace trigger_zones {

/// What Lua gets. Stands for all places that have a zone with this id.
struct handle {
    trigger_zone_id id;
};

struct position {
    dimension_id dimension;
    tripoint_abs_ms pos;
};

struct placement {
    trigger_zone_id id;
    /// North-west corner.
    position where;
    int width = 1;
    int height = 1;
};

/// Places a zone on the map. Loads or generates the map there if needed.
/// Fails without any change if the id is unknown, or if the area is not valid.
auto add(const placement& zone) -> std::expected<void, std::string>;
/// Removes the zone that covers a position, with all parts that touch it and have the same id.
/// Does not run the exit callback. Fails if there is no such zone.
auto remove(const trigger_zone_id& id, const position& where) -> std::expected<void, std::string>;

/// Sorted ids of all zones at a position. Empty optional if the map there is not loaded.
auto ids_at(const position& where) -> std::optional<std::vector<trigger_zone_id>>;
/// Whether a zone with this id covers a position. Empty optional if the map there is not loaded.
auto contains(const trigger_zone_id& id, const position& where) -> std::optional<bool>;

/// False for a character that died or that a script erased.
auto is_present(const Character& who) -> bool;

/// Runs the exit and enter callbacks for the zones that @p who left or entered since the last call.
/// Callbacks can move or kill characters, so do not call this in the middle of a movement.
/// Skips characters outside of the current dimension, as the Lua functions only work in that one.
auto update_character(Character& who) -> void;
/// Calls @ref update_character for the avatar and all NPCs on simulated submaps.
auto update_all_characters() -> void;

} // namespace trigger_zones
