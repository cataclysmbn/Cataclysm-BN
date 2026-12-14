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

auto add_trigger_zone(const sol::table& opts) -> trigger_zones::handle {
    const auto id = get_string(opts, "id").value_or("");
    const auto shape = get_string(opts, "shape").value_or("");
    if (shape != "rect" && shape != "point") {
        throw std::runtime_error("trigger zone: 'shape' must be \"rect\" or \"point\"");
    }
    const auto is_rect = shape == "rect";
    const auto where = here(opts.get<sol::object>("pos"));
    const auto added = trigger_zones::add({
        .id = id,
        .callback_id = get_string(opts, "callback_id").value_or(id),
        .dimension = where.dimension,
        .pos = where.pos,
        .width = is_rect ? get_size(opts, "width") : 1,
        .height = is_rect ? get_size(opts, "height") : 1,
    });
    if (!added) { throw std::runtime_error(added.error()); }
    return {.id = id};
}

} // namespace

auto cata::detail::reg_trigger_zone(sol::state& lua) -> void {
#define UT_CLASS trigger_zones::handle
    {
        DOC("An area that runs the callbacks in `game.trigger_zone_functions`. Comes from mapgen "
            "JSON or from `gapi.add_trigger_zone`. Only names the zone: save the id, not this "
            "object.");
        auto ut = luna::new_usertype<UT_CLASS>(lua, luna::no_bases, luna::no_constructor);

        SET_MEMB_RO(id);
        DOC("True if the zone is defined in mapgen JSON. Such a zone exists at every place that "
            "the mapgen was used, and cannot be removed from Lua.");
        luna::set_prop(ut, "is_json", [](const UT_CLASS& zone) -> bool {
            return trigger_zones::is_json_id(zone.id);
        });
        DOC("False after the zone was removed.");
        luna::set_fx(ut, "exists", [](const UT_CLASS& zone) -> bool {
            return trigger_zones::exists(zone.id);
        });
        DOC("Whether the zone covers a position (TripointAbsMs or TripointBubMs) in the current "
            "dimension. Returns nil for a zone from JSON if the map at the position is not "
            "loaded.");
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
    DOC("Adds an area that runs the callbacks in `game.trigger_zone_functions`, in the current "
        "dimension. It is saved with the world. Characters that already stand in it enter it at "
        "the next check.  ");
    DOC("Throws an error if a zone with this id exists or if an option is not valid.  ");
    DOC("Options:  ");
    DOC("* `id` (string)  ");
    DOC("* `callback_id` (string, optional): Key in `game.trigger_zone_functions`. Defaults to "
        "`id`. Lets several zones share their callbacks.  ");
    DOC("* `shape` (string): `\"rect\"` or `\"point\"`  ");
    DOC("* `pos` (TripointAbsMs or TripointBubMs): North-west corner  ");
    DOC("* `width`, `height` (int): Only for `\"rect\"`, at least 1  ");
    DOC_PARAMS("opts");
    luna::set_fx(lib, "add_trigger_zone", &add_trigger_zone);

    DOC("Removes a zone that was added with `add_trigger_zone`. Does not run `on_character_exit` "
        "for the characters in it.  ");
    DOC("Throws an error if there is no such zone or if it is defined in JSON.");
    DOC_PARAMS("id");
    luna::set_fx(lib, "remove_trigger_zone", [](const std::string& id) -> void {
        const auto removed = trigger_zones::remove(id);
        if (!removed) { throw std::runtime_error(removed.error()); }
    });

    DOC("Returns the zone with this id, or nil. Finds zones from JSON too, even if no map that "
        "uses them exists yet.");
    DOC_PARAMS("id");
    luna::set_fx(
        lib, "get_trigger_zone", [](const std::string& id) -> sol::optional<trigger_zones::handle> {
            if (!trigger_zones::exists(id)) { return sol::nullopt; }
            return trigger_zones::handle{.id = id};
        });

    DOC("Returns all zones that cover a position (TripointAbsMs or TripointBubMs) in the current "
        "dimension. Empty if the map at the position is not loaded.");
    DOC_PARAMS("pos");
    luna::set_fx(
        lib, "get_trigger_zones_at",
        [](const sol::object& pos) -> std::vector<trigger_zones::handle> {
            return trigger_zones::ids_at(here(pos)).value_or(std::vector<std::string>{})
                 | std::views::transform([](const auto& id) {
                       return trigger_zones::handle{.id = id};
                   })
                 | std::ranges::to<std::vector>();
        });
}
