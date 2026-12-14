#include "trigger_zones.h"

#include "avatar.h"
#include "catalua.h"
#include "character.h"
#include "character_id.h"
#include "debug.h"
#include "game.h"
#include "game_constants.h"
#include "json.h"
#include "mapbuffer.h"
#include "mapbuffer_registry.h"
#include "npc.h"
#include "overmap/overmapbuffer.h"
#include "profile.h"
#include "submap.h"
#include "utils/string_formatter.h"
#include "world.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <mutex>
#include <ranges>
#include <set>
#include <utility>

namespace {

constexpr auto save_file = "trigger_zones.json";

/// Mapgen JSON is set up on several threads.
std::mutex json_ids_mutex;
std::set<std::string> json_ids;

/// Zones added from Lua, by id.
std::map<std::string, lua_trigger_zone> lua_zones;
/// Sorted ids of the zones each character was in at its last update. Characters outside of every
/// zone have no entry.
std::map<character_id, std::vector<std::string>> occupied;

auto erase_from_occupied(const std::string& id) -> void {
    for (auto& [who, ids] : occupied) { std::erase(ids, id); }
    std::erase_if(occupied, [](const auto& entry) { return entry.second.empty(); });
}

auto difference(const std::vector<std::string>& from, const std::vector<std::string>& other)
    -> std::vector<std::string> {
    auto result = std::vector<std::string>{};
    std::ranges::set_difference(from, other, std::back_inserter(result));
    return result;
}

auto exists_character(const character_id& id) -> bool {
    return id == get_avatar().getID() || g->find_npc(id) != nullptr;
}

} // namespace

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

auto lua_trigger_zone::contains(const tripoint_abs_ms& p) const -> bool {
    const auto offset = p - pos;
    return offset.z() == 0 && offset.x() >= 0 && offset.x() < width && offset.y() >= 0
        && offset.y() < height;
}

auto lua_trigger_zone::serialize(JsonOut& jsout) const -> void {
    jsout.start_object();
    jsout.member("id", id);
    jsout.member("callback_id", callback_id);
    jsout.member("dimension", dimension);
    jsout.member("pos", pos);
    jsout.member("width", width);
    jsout.member("height", height);
    jsout.end_object();
}

auto lua_trigger_zone::deserialize(JsonIn& jsin) -> void {
    const auto jo = jsin.get_object();
    jo.read("id", id);
    jo.read("callback_id", callback_id);
    jo.read("dimension", dimension);
    jo.read("pos", pos);
    jo.read("width", width);
    jo.read("height", height);
}

namespace trigger_zones {

auto register_json_id(const std::string& id) -> void {
    const auto lock = std::lock_guard(json_ids_mutex);
    json_ids.insert(id);
}

auto is_json_id(const std::string& id) -> bool {
    const auto lock = std::lock_guard(json_ids_mutex);
    return json_ids.contains(id);
}

auto clear_json_ids() -> void {
    const auto lock = std::lock_guard(json_ids_mutex);
    json_ids.clear();
}

auto add(const lua_trigger_zone& zone) -> std::expected<void, std::string> {
    if (zone.id.empty()) { return std::unexpected("a trigger zone needs an id"); }
    if (zone.width < 1 || zone.height < 1) {
        return std::unexpected(
            string_format("trigger zone '%s' needs a width and height of at least 1", zone.id));
    }
    if (is_json_id(zone.id)) {
        return std::unexpected(
            string_format("trigger zone '%s' is already defined in JSON", zone.id));
    }
    if (!lua_zones.emplace(zone.id, zone).second) {
        return std::unexpected(string_format("trigger zone '%s' already exists", zone.id));
    }
    return {};
}

auto remove(const std::string& id) -> std::expected<void, std::string> {
    if (lua_zones.erase(id) == 0) {
        return std::unexpected(string_format(
            is_json_id(id)
                ? "trigger zone '%s' is defined in JSON and cannot be removed from Lua"
                : "there is no trigger zone '%s'",
            id));
    }
    erase_from_occupied(id);
    return {};
}

auto remove_dimension(const dimension_id& dimension) -> void {
    std::erase_if(lua_zones, [&](const auto& entry) {
        if (entry.second.dimension != dimension) { return false; }
        erase_from_occupied(entry.first);
        return true;
    });
}

auto find(const std::string& id) -> const lua_trigger_zone* {
    const auto it = lua_zones.find(id);
    return it != lua_zones.end() ? &it->second : nullptr;
}

auto exists(const std::string& id) -> bool { return find(id) != nullptr || is_json_id(id); }

auto callback_id(const std::string& id) -> std::string {
    const auto* const zone = find(id);
    return zone != nullptr ? zone->callback_id : id;
}

auto ids_at(const position& where) -> std::optional<std::vector<std::string>> {
    const auto split = project_remain<coords::sm>(where.pos);
    auto* const buffer = MAPBUFFER_REGISTRY.find(where.dimension);
    const auto* const sm =
        buffer != nullptr ? buffer->lookup_submap_in_memory(split.quotient_tripoint) : nullptr;
    if (sm == nullptr) { return std::nullopt; }

    auto ids = std::vector<std::string>{};
    for (const auto& part : sm->trigger_zones) {
        // The map can have zones of a mod that was removed.
        if (part.area.contains(split.remainder) && is_json_id(part.id)) { ids.push_back(part.id); }
    }
    for (const auto& [id, zone] : lua_zones) {
        if (zone.dimension == where.dimension && zone.contains(where.pos)) { ids.push_back(id); }
    }
    std::ranges::sort(ids);
    const auto duplicates = std::ranges::unique(ids);
    ids.erase(duplicates.begin(), duplicates.end());
    return ids;
}

auto contains(const std::string& id, const position& where) -> std::optional<bool> {
    if (const auto* const zone = find(id)) {
        return zone->dimension == where.dimension && zone->contains(where.pos);
    }
    return ids_at(where).transform([&](const auto& ids) { return std::ranges::contains(ids, id); });
}

auto update_character(Character& who) -> void {
    ZoneScopedN("trigger_zones_update_character");
    const auto who_id = who.getID();
    if (!who_id.is_valid() || who.is_fake() || who.is_hallucination()) { return; }
    if (who.is_dead_state()) {
        occupied.erase(who_id);
        return;
    }
    auto now = ids_at({.dimension = who.get_dimension(), .pos = who.abs_pos()});
    if (!now) { return; }

    const auto it = occupied.find(who_id);
    const auto before = it != occupied.end() ? it->second : std::vector<std::string>{};
    if (*now == before) { return; }

    const auto exited = difference(before, *now);
    const auto entered = difference(*now, before);
    // Update the state first: a callback that moves the character is then handled by the next call.
    if (now->empty()) {
        occupied.erase(who_id);
    } else {
        occupied[who_id] = std::move(*now);
    }

    // A callback can kill the character or make the player control another one.
    const auto can_continue = [&]() { return who.getID() == who_id && !who.is_dead_state(); };
    for (const auto& id : exited) {
        if (!can_continue()) { return; }
        cata::run_lua_trigger_zone_event(cata::trigger_zone_event::exit, id, who);
    }
    for (const auto& id : entered) {
        if (!can_continue()) { return; }
        // An earlier callback can have removed the zone.
        const auto current = occupied.find(who_id);
        if (current == occupied.end() || !std::ranges::contains(current->second, id)) { continue; }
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

auto reset() -> void {
    lua_zones.clear();
    occupied.clear();
}

auto serialize(JsonOut& jsout) -> void {
    jsout.start_object();
    jsout.member("zones", lua_zones | std::views::values | std::ranges::to<std::vector>());
    jsout.member("occupied");
    jsout.start_array();
    for (const auto& [who, ids] : occupied) {
        // NPCs that died in a zone.
        if (!exists_character(who)) { continue; }
        jsout.start_object();
        jsout.member("character", who);
        jsout.member("zones", ids);
        jsout.end_object();
    }
    jsout.end_array();
    jsout.end_object();
}

auto deserialize(JsonIn& jsin) -> void {
    reset();
    const auto data = jsin.get_object();
    data.allow_omitted_members();
    for (const JsonValue& value : data.get_array("zones")) {
        auto zone = lua_trigger_zone{};
        value.read(zone);
        if (const auto added = add(zone); !added) {
            debugmsg("Dropped a saved trigger zone: %s", added.error());
        }
    }
    for (const JsonObject entry : data.get_array("occupied")) {
        auto who = character_id{};
        auto ids = std::vector<std::string>{};
        entry.read("character", who);
        entry.read("zones", ids);
        std::erase_if(ids, [](const auto& id) { return !exists(id); });
        std::ranges::sort(ids);
        if (!ids.empty()) { occupied[who] = std::move(ids); }
    }
}

auto save(const world& active_world) -> bool {
    return active_world.write_to_file(
        save_file,
        [](std::ostream& stream) {
            auto jsout = JsonOut(stream);
            serialize(jsout);
        },
        "trigger zones");
}

auto load(const world& active_world) -> void {
    reset();
    active_world.read_from_file(
        save_file,
        [](std::istream& stream) {
            auto jsin = JsonIn(stream);
            deserialize(jsin);
        },
        true);
}

} // namespace trigger_zones
