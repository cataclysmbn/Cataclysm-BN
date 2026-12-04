#pragma once

#include "game/game_constants.h"
#include "item/item.h"
#include "math/coordinates.h"
#include "units/units.h"
#include "utils/type_id.h"

#include <bitset>
#include <cstddef>
#include <vector>

class submap;
class mapbuffer;

/// Calls @p fn once for each tile of @p field_cache, in list order. A tile gets one more entry each
/// time a field type that it does not have is added, and keeps its entries after its fields are
/// removed, until the next compaction. Use this for work that must happen once per tile, such as
/// field aging. Example: {(0,0), (1,0), (0,0)} calls (0,0), (1,0).
template <typename Fn>
auto for_each_field_tile(const std::vector<point_sm_ms>& field_cache, Fn&& fn) -> void {
    auto seen = std::bitset<SEEX * SEEY>{};
    for (const auto& local : field_cache) {
        const auto idx = static_cast<std::size_t>(local.x() + local.y() * SEEX);
        if (seen.test(idx)) { continue; }
        seen.set(idx);
        fn(local);
    }
}

/**
 * Create byproducts of item combustion.  Pure function — no map context needed.
 * Appends newly spawned items to @p out.
 */
void create_burnproducts(
    std::vector<detached_ptr<item>>& out, const item& fuel, const units::mass& burned_mass);

/**
 * Process all fields in a single loaded submap.
 *
 * This is the canonical field-processing entry point for ALL loaded submaps,
 * regardless of whether they are inside or outside the player's render bubble.
 * It is called by game::world_tick() every turn for every loaded submap.
 *
 * Handles:
 *   • Field aging and half-life decay.
 *   • Fire: terrain fuel consumption, item burning, intensity growth,
 *     horizontal/z-level spreading.
 *   • Gas fields: simplified spreading (no wind).
 *   • Electricity, fire vents, incendiary, shock vents, acid vents, bees,
 *     push-items, fungicidal gas, radiation, wandering fields.
 *
 * Known omissions (render-context-dependent):
 *   • Vehicle fire damage      (TODO: requires coordinate translation).
 *   • NPC complaints / scent   (player-centric, handled by creature_in_field).
 *   • Transparency cache flush (handled on next in-bubble load, unless already within bubble).
 *   • Monster spawning         (TODO: deferred to submap spawn system).
 *   • Fungal haze spreading    (TODO: requires fungal_effects with map context).
 *   • Item detonation in fire  (TODO: explosion creation needs map).
 *
 * @return  true if any fire field remains alive after processing.
 *          world_tick() uses this to request adjacent submap loading.
 */
auto process_fields_in_submap(
    const dimension_id& dim, submap& sm, const tripoint_abs_sm& pos, mapbuffer& mb) -> bool;
