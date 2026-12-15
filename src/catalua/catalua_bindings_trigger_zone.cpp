#include "catalua_bindings.h"
#include "catalua_bindings_game_internal.h"
#include "catalua_bindings_utils.h"
#include "catalua_coord.h"
#include "catalua_luna.h"
#include "catalua_luna_doc.h"
#include "map/map.h"
#include "map/trigger_zones.h"
#include "utils/string_formatter.h"

#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

/// Accepts the two coordinate types that scripts usually have at hand.
auto to_abs_pos(const sol::object& pos) -> tripoint_abs_ms {
    namespace lua_coords = cata::detail::lua_coords;
    if (pos.is<lua_coords::lua_tripoint_coord>()) {
        const auto& coord = pos.as<lua_coords::lua_tripoint_coord>();
        if (const auto abs = lua_coords::as_cpp<tripoint_abs_ms>(coord)) { return *abs; }
        if (const auto bub = lua_coords::as_cpp<tripoint_bub_ms>(coord)) {
            return map_local_to_abs(get_map(), *bub);
        }
    }
    throw std::runtime_error("expected a TripointAbsMs or TripointBubMs position");
}

auto here(const sol::object& pos) -> trigger_zones::position {
    return {.dimension = get_map().get_bound_dimension(), .pos = to_abs_pos(pos)};
}

auto get_string(const sol::table& opts, const char* const key) -> std::optional<std::string> {
    const auto value = opts.get<sol::object>(key);
    if (value.get_type() == sol::type::lua_nil) { return std::nullopt; }
    if (value.get_type() != sol::type::string) {
        throw std::runtime_error(string_format("trigger zone: '%s' must be a string", key));
    }
    return value.as<std::string>();
}

auto get_size(const sol::table& opts, const char* const key) -> int {
    const auto value = opts.get<sol::object>(key);
    if (!value.is<int>()) {
        throw std::runtime_error(string_format("trigger zone: '%s' must be an integer", key));
    }
    return value.as<int>();
}

auto add_trigger_zone(const sol::table& opts) -> void {
    const auto shape = get_string(opts, "shape").value_or("");
    if (shape != "rect" && shape != "point") {
        throw std::runtime_error("trigger zone: 'shape' must be \"rect\" or \"point\"");
    }
    const auto is_rect = shape == "rect";
    const auto added = trigger_zones::add({
        .id = trigger_zone_id(get_string(opts, "id").value_or("")),
        .where = here(opts.get<sol::object>("pos")),
        .width = is_rect ? get_size(opts, "width") : 1,
        .height = is_rect ? get_size(opts, "height") : 1,
    });
    if (!added) { throw std::runtime_error(added.error()); }
}

} // namespace

auto cata::detail::reg_trigger_zone(sol::state& lua) -> void {
#define UT_CLASS trigger_zones::handle
    {
        DOC("An area that runs Lua callbacks. Defined in JSON, placed by mapgen or by "
            "`gapi.add_trigger_zone`. Stands for all places that have a zone with this id.");
        auto ut = luna::new_usertype<UT_CLASS>(lua, luna::no_bases, luna::no_constructor);

        luna::set_prop(ut, "id", [](const UT_CLASS& zone) -> std::string { return zone.id.str(); });
        DOC("Whether a zone with this id covers a position (TripointAbsMs or TripointBubMs) in "
            "the current dimension. Returns nil if the map at the position is not loaded.");
        luna::set_fx(
            ut, "contains",
            [](const UT_CLASS& zone, const sol::object& pos) -> sol::optional<bool> {
                const auto result = trigger_zones::contains(zone.id, here(pos));
                return result ? sol::optional<bool>(*result) : sol::nullopt;
            });
    }
#undef UT_CLASS
}

auto cata::detail::reg_game_api_trigger_zones(luna::userlib& lib) -> void {
    DOC("Places a trigger zone on the map of the current dimension. It is saved with the map. "
        "Characters that already stand in it enter it at the next check.  ");
    DOC("Loads or generates the map there if needed, which can take a moment.  ");
    DOC("Throws an error if an option is not valid, or if a Lua mapgen function adds a zone to the "
        "tile that it is making. Use the `on_mapgen_postprocess` hook for that.  ");
    DOC("Options:  ");
    DOC("* `id` (string): Id of a `trigger_zone` from JSON  ");
    DOC("* `shape` (string): `\"rect\"` or `\"point\"`  ");
    DOC("* `pos` (TripointAbsMs or TripointBubMs): North-west corner  ");
    DOC("* `width`, `height` (int): Only for `\"rect\"`, at least 1  ");
    DOC_PARAMS("opts");
    luna::set_fx(lib, "add_trigger_zone", &add_trigger_zone);

    DOC("Removes the zone with this id that covers a position (TripointAbsMs or TripointBubMs) in "
        "the current dimension. Works for zones from mapgen and from Lua. Zones with the same id "
        "that touch are one zone. Does not run `on_character_exit` for the characters in it.  ");
    DOC("Throws an error if there is no such zone.");
    DOC_PARAMS("id", "pos");
    luna::set_fx(
        lib, "remove_trigger_zone", [](const std::string& id, const sol::object& pos) -> void {
            const auto removed = trigger_zones::remove(trigger_zone_id(id), here(pos));
            if (!removed) { throw std::runtime_error(removed.error()); }
        });

    DOC("Returns the zone with this id, or nil if JSON does not define it. The zone does not need "
        "to be on the map.");
    DOC_PARAMS("id");
    luna::set_fx(
        lib, "get_trigger_zone", [](const std::string& id) -> sol::optional<trigger_zones::handle> {
            const auto zone = trigger_zone_id(id);
            if (!zone.is_valid()) { return sol::nullopt; }
            return trigger_zones::handle{.id = zone};
        });

    DOC("Returns all zones that cover a position (TripointAbsMs or TripointBubMs) in the current "
        "dimension. Empty if the map at the position is not loaded.");
    DOC_PARAMS("pos");
    luna::set_fx(
        lib, "get_trigger_zones_at",
        [](const sol::object& pos) -> std::vector<trigger_zones::handle> {
            return trigger_zones::ids_at(here(pos)).value_or(std::vector<trigger_zone_id>{})
                 | std::views::transform([](const auto& id) {
                       return trigger_zones::handle{.id = id};
                   })
                 | std::ranges::to<std::vector>();
        });
}
