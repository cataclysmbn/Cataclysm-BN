#include "decal.h"

#include "../utils/enum_conversions.h"
#include "../utils/string_formatter.h"
#include "map.h"
#include "submap.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <iterator>
#include <ranges>
#include <string_view>
#include <system_error>
#include <utility>

namespace io {
template <> auto enum_to_string<decal_layer>(decal_layer data) -> std::string {
    switch (data) {
        case decal_layer::ground:
            return "GROUND";
        case decal_layer::above_furniture:
            return "ABOVE_FURNITURE";
        case decal_layer::above_items:
            return "ABOVE_ITEMS";
        case decal_layer::above_vehicles:
            return "ABOVE_VEHICLES";
        case decal_layer::above_all:
            return "ABOVE_ALL";
        case decal_layer::num_layers:
            break;
    }
    debugmsg("Invalid decal_layer");
    abort();
}
} // namespace io

namespace {

constexpr auto num_layers = static_cast<int>(decal_layer::num_layers);

auto is_valid_layer(const decal_layer layer) -> bool {
    return std::to_underlying(layer) >= 0 && std::to_underlying(layer) < num_layers;
}

auto all_layers() {
    return std::views::iota(0, num_layers)
         | std::views::transform([](const int i) { return static_cast<decal_layer>(i); });
}

/// The layer is part of the cosmetic type, so decals need no new save format.
/// These strings are written to save files: do not rename them.
auto cosmetic_type(const decal_layer layer) -> const std::string& { // *NOPAD*
    static const auto types = std::array<std::string, num_layers>{
        "DECAL_GROUND", "DECAL_ABOVE_FURNITURE", "DECAL_ABOVE_ITEMS", "DECAL_ABOVE_VEHICLES",
        "DECAL_ABOVE_ALL"};
    return types[std::to_underlying(layer)];
}

auto is_valid_placement(const decal& d) -> bool {
    return std::abs(d.offset.x) <= decals::max_offset && std::abs(d.offset.y) <= decals::max_offset
        && d.rotation >= 0 && d.rotation < 360 && d.rotation % 45 == 0;
}

/// Saved text of a decal: `offset_x,offset_y,rotation,tint,tile_id`. The tint may be empty.
/// The id is last, so it can hold any character.
auto encode(const decal& d) -> std::string {
    const auto tint =
        d.tint ? string_format("#%02x%02x%02x%02x", d.tint->r, d.tint->g, d.tint->b, d.tint->a)
               : std::string();
    return string_format("%d,%d,%d,%s,%s", d.offset.x, d.offset.y, d.rotation, tint, d.tile_id);
}

/// Removes and returns the text before the next comma.
auto take_part(std::string_view& text) -> std::optional<std::string_view> { // *NOPAD*
    const auto comma = text.find(',');
    if (comma == std::string_view::npos) { return std::nullopt; }
    const auto part = text.substr(0, comma);
    text.remove_prefix(comma + 1);
    return part;
}

auto take_int(std::string_view& text) -> std::optional<int> { // *NOPAD*
    const auto part = take_part(text);
    if (!part) { return std::nullopt; }
    auto value = 0;
    const auto* const end = part->data() + part->size();
    const auto [ptr, error] = std::from_chars(part->data(), end, value);
    if (error != std::errc{} || ptr != end) { return std::nullopt; }
    return value;
}

/// Returns nothing for text that `encode` cannot have written.
auto decode(std::string_view text, const decal_layer layer) -> std::optional<decal> {
    const auto x = take_int(text);
    const auto y = take_int(text);
    const auto rotation = take_int(text);
    const auto tint = take_part(text);
    if (!x || !y || !rotation || !tint || text.empty()) { return std::nullopt; }

    auto result = decal{
        .tile_id = std::string(text),
        .layer = layer,
        .offset = point(*x, *y),
        .rotation = *rotation,
    };
    if (!tint->empty()) { result.tint = RGBColor::try_parse(std::string(*tint)); }
    if (!is_valid_placement(result)) { return std::nullopt; }
    return result;
}

} // namespace

namespace decals {

auto add(map& here, const tripoint_bub_ms& p, const decal& new_decal) -> bool {
    if (new_decal.tile_id.empty() || !is_valid_layer(new_decal.layer)
        || !is_valid_placement(new_decal)) {
        return false;
    }

    auto local = point_sm_ms{};
    auto* const sm = here.get_submap_at(p, local);
    if (sm == nullptr) { return false; }

    const auto& type = cosmetic_type(new_decal.layer);
    const auto text = encode(new_decal);
    const auto exists = std::ranges::any_of(sm->cosmetics, [&](const auto& c) {
        return c.pos == local && c.type == type && c.str == text;
    });
    if (exists) { return false; }

    sm->is_uniform = false;
    sm->insert_cosmetic(local, type, text);
    return true;
}

auto remove(map& here, const tripoint_bub_ms& p, const decal_filter& filter) -> int {
    if (filter.layer && !is_valid_layer(*filter.layer)) { return 0; }

    auto local = point_sm_ms{};
    auto* const sm = here.get_submap_at(p, local);
    if (sm == nullptr) { return 0; }

    const auto matches = [&](const submap::cosmetic_t& c) {
        if (c.pos != local) { return false; }
        return std::ranges::any_of(all_layers(), [&](const decal_layer layer) {
            if ((filter.layer && layer != *filter.layer) || c.type != cosmetic_type(layer)) {
                return false;
            }
            if (!filter.tile_id) { return true; }
            const auto found = decode(c.str, layer);
            return found && found->tile_id == *filter.tile_id;
        });
    };
    const auto removed = static_cast<int>(std::erase_if(sm->cosmetics, matches));
    if (removed > 0) { sm->is_uniform = false; }
    return removed;
}

auto on_layer(const map& here, const tripoint_bub_ms& p, const decal_layer layer)
    -> std::vector<decal> {
    auto result = std::vector<decal>{};
    if (!is_valid_layer(layer)) { return result; }

    auto local = point_sm_ms{};
    const auto* const sm = here.get_submap_at(p, local);
    if (sm == nullptr) { return result; }

    const auto& type = cosmetic_type(layer);
    for (const auto& c : sm->cosmetics) {
        if (c.pos != local || c.type != type) { continue; }
        if (auto found = decode(c.str, layer)) { result.push_back(std::move(*found)); }
    }
    return result;
}

auto at(const map& here, const tripoint_bub_ms& p) -> std::vector<decal> {
    auto result = std::vector<decal>{};
    for (const auto layer : all_layers()) {
        std::ranges::move(on_layer(here, p, layer), std::back_inserter(result));
    }
    return result;
}

} // namespace decals
