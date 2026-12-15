#include "trigger_zones.h"

#include "avatar.h"
#include "catalua.h"
#include "character.h"
#include "debug.h"
#include "game.h"
#include "game_constants.h"
#include "json.h"
#include "map.h"
#include "mapbuffer.h"
#include "mapbuffer_registry.h"
#include "mapgen/mapgen_functions.h"
#include "npc.h"
#include "overmap/overmapbuffer.h"
#include "profile.h"
#include "submap.h"
#include "submap_load_manager.h"
#include "type_id_implement.h"
#include "utils/generic_factory.h"
#include "utils/string_formatter.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <string_view>
#include <utility>

namespace {

generic_factory<trigger_zone_type> trigger_zone_factory("trigger zone", "trigger_zone");

constexpr auto lua_prefix = std::string_view("lua:");

auto difference(const std::vector<trigger_zone_id>& from, const std::vector<trigger_zone_id>& other)
    -> std::vector<trigger_zone_id> {
    auto result = std::vector<trigger_zone_id>{};
    std::ranges::set_difference(
        from, other, std::back_inserter(result), {}, &trigger_zone_id::str, &trigger_zone_id::str);
    return result;
}

using abs_area = inclusive_rectangle<point_abs_ms>;

auto to_abs(const trigger_zone_part& part, const tripoint_abs_sm& sm_pos) -> abs_area {
    return {project_combine(sm_pos.xy(), part.area.p_min),
            project_combine(sm_pos.xy(), part.area.p_max)};
}

/// Whether the areas overlap or share an edge.
auto touches(const abs_area& a, const abs_area& b) -> bool {
    const auto gap_x = std::max(a.p_min.x(), b.p_min.x()) - std::min(a.p_max.x(), b.p_max.x());
    const auto gap_y = std::max(a.p_min.y(), b.p_min.y()) - std::min(a.p_max.y(), b.p_max.y());
    return std::max(gap_x, 0) + std::max(gap_y, 0) <= 1;
}

/// Without this, a tile at the border of the loaded map is dropped without saving the change.
auto mark_changed(const dimension_id& dimension, const tripoint_abs_sm& pos) -> void {
    submap_loader.mark_dirty(dimension, project_to<coords::omt>(pos));
}

/// Takes the parts with this id that touch @p area from a submap. Returns their areas.
auto take_parts(
    mapbuffer& buffer, const tripoint_abs_sm& pos, const trigger_zone_id& id, const abs_area& area)
    -> std::vector<abs_area> {
    auto* const sm = buffer.get_submap(pos, {.mode = mapbuffer_lookup_mode::load_from_disk});
    auto taken = std::vector<abs_area>{};
    if (sm == nullptr) { return taken; }
    std::erase_if(sm->trigger_zones, [&](const trigger_zone_part& part) {
        const auto part_area = to_abs(part, pos);
        if (part.id != id || !touches(part_area, area)) { return false; }
        taken.push_back(part_area);
        return true;
    });
    if (!taken.empty()) { mark_changed(buffer.get_dimension_id(), pos); }
    return taken;
}

} // namespace

IMPLEMENT_STRING_ID(trigger_zone_type, trigger_zone_factory)

auto trigger_zone_type::load(const JsonObject& jo, const std::string& /*src*/) -> void {
    optional(jo, was_loaded, "on_character_enter", on_character_enter);
    optional(jo, was_loaded, "on_character_exit", on_character_exit);
}

auto trigger_zone_type::check() const -> void {
    const auto check_callback = [&](const std::string& field, const std::string& value) {
        if (value.empty() || (value.starts_with(lua_prefix) && value.size() > lua_prefix.size())) {
            return;
        }
        debugmsg("Trigger zone \"%s\" has %s \"%s\", which must have the form \"lua:NAME\"",
                 id.str(), field, value);
    };
    check_callback("on_character_enter", on_character_enter);
    check_callback("on_character_exit", on_character_exit);
}

auto trigger_zone_part::operator==(const trigger_zone_part& other) const -> bool {
    return id == other.id && area.p_min == other.area.p_min && area.p_max == other.area.p_max;
}

auto trigger_zone_part::rotated(const int turns) const -> trigger_zone_part {
    const auto dim = point{SEEX, SEEY};
    const auto a = area.p_min.rotate(turns, dim);
    const auto b = area.p_max.rotate(turns, dim);
    return {
        .id = id,
        .area = {{std::min(a.x(), b.x()), std::min(a.y(), b.y())},
                 {std::max(a.x(), b.x()), std::max(a.y(), b.y())}},
    };
}

auto trigger_zone_part::serialize(JsonOut& jsout) const -> void {
    jsout.start_object();
    jsout.member("id", id);
    jsout.member("min", area.p_min);
    jsout.member("max", area.p_max);
    jsout.end_object();
}

auto trigger_zone_part::deserialize(JsonIn& jsin) -> void {
    const auto jo = jsin.get_object();
    jo.read("id", id);
    jo.read("min", area.p_min);
    jo.read("max", area.p_max);
}

namespace trigger_zones {

auto add(const placement& zone) -> std::expected<void, std::string> {
    const auto& [dimension, pos] = zone.where;
    if (!zone.id.is_valid()) {
        return std::unexpected(string_format("there is no trigger zone type '%s'", zone.id));
    }
    if (zone.width < 1 || zone.height < 1) {
        return std::unexpected(
            string_format("trigger zone '%s' needs a width and height of at least 1", zone.id));
    }
    auto& buffer = MAPBUFFER_REGISTRY.get(dimension);
    const auto last = pos + point_rel_ms(zone.width - 1, zone.height - 1);
    if (pos.z() < -OVERMAP_DEPTH || pos.z() > OVERMAP_HEIGHT
        || buffer.is_outside_pocket_dimension_bounds(pos)
        || buffer.is_outside_pocket_dimension_bounds(last)) {
        return std::unexpected(string_format("trigger zone '%s' is outside of the map", zone.id));
    }

    struct target {
        tripoint_abs_sm pos;
        submap* sm;
    };
    auto targets = std::vector<target>{};
    const auto first_sm = project_to<coords::sm>(pos);
    const auto last_sm = project_to<coords::sm>(last);
    for (const auto& sm_pos : tripoint_range<tripoint_abs_sm>(first_sm, last_sm)) {
        if (buffer.lookup_submap_in_memory(sm_pos) == nullptr
            && is_generating_omt(dimension, project_to<coords::omt>(sm_pos))) {
            return std::unexpected(string_format(
                "trigger zone '%s' is on a map that is still being generated. Use "
                "place_trigger_zones in JSON or the on_mapgen_postprocess hook",
                zone.id));
        }
        auto* const sm =
            buffer.get_submap(sm_pos, {.mode = mapbuffer_lookup_mode::load_or_generate});
        if (sm == nullptr) {
            return std::unexpected(
                string_format("the map for trigger zone '%s' could not be made", zone.id));
        }
        targets.push_back({.pos = sm_pos, .sm = sm});
    }
    for (const auto& [sm_pos, sm] : targets) {
        const auto origin = project_to<coords::ms>(sm_pos);
        const auto from =
            point_sm_ms(std::max(pos.x() - origin.x(), 0), std::max(pos.y() - origin.y(), 0));
        const auto to = point_sm_ms(
            std::min(last.x() - origin.x(), SEEX - 1), std::min(last.y() - origin.y(), SEEY - 1));
        sm->add_trigger_zone({.id = zone.id, .area = {from, to}});
        mark_changed(dimension, sm_pos);
    }
    return {};
}

auto remove(const trigger_zone_id& id, const position& where) -> std::expected<void, std::string> {
    auto& buffer = MAPBUFFER_REGISTRY.get(where.dimension);
    const auto split = project_remain<coords::sm>(where.pos);
    auto* const start =
        buffer.get_submap(split.quotient_tripoint, {.mode = mapbuffer_lookup_mode::load_from_disk});
    const auto covers = [&](const trigger_zone_part& part) {
        return part.id == id && part.area.contains(split.remainder);
    };
    if (start == nullptr || std::ranges::none_of(start->trigger_zones, covers)) {
        return std::unexpected(
            string_format("there is no trigger zone '%s' at %s", id, where.pos.to_string()));
    }

    // Follows the zone from part to part. The list grows while this walks over it.
    auto removed =
        take_parts(buffer, split.quotient_tripoint, id, abs_area(where.pos.xy(), where.pos.xy()));
    for (auto i = std::size_t{0}; i < removed.size(); ++i) {
        const auto area = removed[i];
        // All submaps that have a tile next to the part.
        const auto from = project_to<coords::sm>(area.p_min + point_rel_ms(-1, -1));
        const auto to = project_to<coords::sm>(area.p_max + point_rel_ms(1, 1));
        for (const auto& sm_pos : point_range<point_abs_sm>(from, to)) {
            const auto found = take_parts(buffer, tripoint_abs_sm(sm_pos, where.pos.z()), id, area);
            removed.insert(removed.end(), found.begin(), found.end());
        }
    }

    // Without this, the characters in the zone would leave it at the next check.
    const auto forget = [&](Character& who) {
        const auto at = who.abs_pos();
        if (who.get_dimension() != where.dimension || at.z() != where.pos.z()) { return; }
        if (std::ranges::any_of(removed, [&](const auto& area) {
                return area.contains(at.xy());
            })) {
            std::erase(who.occupied_trigger_zones, id);
        }
    };
    forget(get_avatar());
    for (const auto& guy : get_overmapbuffer(where.dimension).get_overmap_npcs()) { forget(*guy); }
    return {};
}

auto ids_at(const position& where) -> std::optional<std::vector<trigger_zone_id>> {
    const auto split = project_remain<coords::sm>(where.pos);
    auto* const buffer = MAPBUFFER_REGISTRY.find(where.dimension);
    const auto* const sm =
        buffer != nullptr ? buffer->lookup_submap_in_memory(split.quotient_tripoint) : nullptr;
    if (sm == nullptr) { return std::nullopt; }

    auto ids = std::vector<trigger_zone_id>{};
    for (const auto& part : sm->trigger_zones) {
        // The map can have zones of a mod that was removed.
        if (part.area.contains(split.remainder) && part.id.is_valid()) { ids.push_back(part.id); }
    }
    std::ranges::sort(ids, {}, &trigger_zone_id::str);
    const auto duplicates = std::ranges::unique(ids);
    ids.erase(duplicates.begin(), duplicates.end());
    return ids;
}

auto contains(const trigger_zone_id& id, const position& where) -> std::optional<bool> {
    return ids_at(where).transform([&](const auto& ids) { return std::ranges::contains(ids, id); });
}

auto is_present(const Character& who) -> bool {
    // An erased NPC keeps its hit points.
    const auto* const guy = who.as_npc();
    return guy != nullptr ? !guy->is_dead() : !who.is_dead_state();
}

auto update_character(Character& who) -> void {
    ZoneScopedN("trigger_zones_update_character");
    if (who.is_fake() || who.is_hallucination() || !is_present(who)) { return; }
    if (who.get_dimension() != get_map().get_bound_dimension()) { return; }
    auto now = ids_at({.dimension = who.get_dimension(), .pos = who.abs_pos()});
    if (!now || *now == who.occupied_trigger_zones) { return; }

    // Update the state first: a callback that moves the character is then handled by the next call.
    const auto before = std::exchange(who.occupied_trigger_zones, std::move(*now));
    const auto exited = difference(before, who.occupied_trigger_zones);
    const auto entered = difference(who.occupied_trigger_zones, before);

    // A callback can kill the character or make the player control another one.
    const auto who_id = who.getID();
    const auto can_continue = [&]() { return who.getID() == who_id && is_present(who); };
    for (const auto& id : exited) {
        if (!can_continue()) { return; }
        cata::run_lua_trigger_zone_event(cata::trigger_zone_event::exit, id, who);
    }
    for (const auto& id : entered) {
        if (!can_continue()) { return; }
        // An earlier callback can have removed the zone.
        if (!std::ranges::contains(who.occupied_trigger_zones, id)) { continue; }
        cata::run_lua_trigger_zone_event(cata::trigger_zone_event::enter, id, who);
    }
}

auto update_all_characters() -> void {
    ZoneScopedN("trigger_zones_update_all_characters");
    update_character(get_avatar());
    // Callbacks can add or remove NPCs, so walk over a copy that keeps them alive.
    const auto npcs = g->raw_npcs() | std::ranges::to<std::vector>();
    for (const auto& guy : npcs) {
        if (guy->is_simulated()) { update_character(*guy); }
    }
}

} // namespace trigger_zones
