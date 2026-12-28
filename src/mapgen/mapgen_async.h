#pragma once

#include "calendar.h"
#include "catalua_threaded_hook_types.h"
#include "coordinates.h"
#include "type_id.h"

#include <string>
#include <vector>

namespace cata {
struct lua_state;
} // namespace cata

/**
 * Deferred Lua mapgen post-process hook.
 *
 * When mapgen_constructor::generate() runs on a worker thread, the Lua
 * on_mapgen_postprocess hook cannot execute in place (Lua is not
 * thread-safe).  Instead, the hook parameters are pushed here and
 * drained on the main thread after worker mapgen completes.
 *
 * The submaps are already in the mapbuffer when the hook runs, so the main
 * thread binds a mapgen constructor to those resident submaps to give the hook
 * the same mapgen surface it would have received on the main thread.
 */
struct deferred_mapgen_hook {
    dimension_id dim;
    tripoint_abs_omt omt_pos;
    time_point when;
    /// Results from threaded hook pre-passes run on the worker thread.
    /// Empty when no threaded on_mapgen_postprocess hooks are registered.
    std::vector<cata::hook_pre_result> pre_results;
};

/**
 * Deferred autonote for a map extra placed on a worker thread.
 *
 * apply_map_extra() skips auto_note_settings (not thread-safe) when called
 * from a pool worker.  The relevant data is pushed here and processed on the
 * main thread by run_deferred_autonotes(), which mirrors the note-placement
 * logic that would have run inline on the main thread.
 */
struct deferred_autonote {
    dimension_id dim;
    tripoint_abs_omt omt_pos;
    std::string extra_id; // raw string backing a string_id<map_extra>
};

/** Push a hook entry from a worker thread (thread-safe).
 *  No-op if no on_mapgen_postprocess hooks are registered — avoids queuing
 *  deferred entries that will be discarded anyway. */
void push_deferred_mapgen_hook(deferred_mapgen_hook h);

/**
 * Update the cached flag used by push_deferred_mapgen_hook() to decide
 * whether any on_mapgen_postprocess hooks are registered.
 *
 * Must be called on the main thread after all mod scripts have finished
 * loading (i.e. after init::load_main_lua_scripts).  Thread-safe write via
 * std::atomic — no Android fallback needed (plain bool, not atomic_ref).
 */
void refresh_mapgen_postprocess_hook_presence(cata::lua_state& state);

/**
 * Drain all deferred hooks and run each one on the main thread.
 *
 * For each entry, binds a mapgen constructor to the mapbuffer-owned submaps and
 * calls run_on_mapgen_postprocess_hooks(). Modifications from the hook land
 * directly on those submap objects.
 *
 * Must be called on the main thread only (Lua is not thread-safe).
 * Called by map::shift() and the submap load manager after worker mapgen completes.
 */
void run_deferred_mapgen_hooks();

/// The kind of map work that a seed is for. mapgen_rng_seed() takes the first three for a tile.
/// The shared arguments of a special use rng_seed() directly, with the place of the placement.
enum class mapgen_rng_use : int {
    /// The pick of the mapgen function of the tile.
    pick = 1,
    /// The rest of the map of the tile.
    generate,
    /// The Lua postprocess hooks of the tile, run at once or from the queue.
    hooks,
    /// The mapgen parameters of an overmap special, which all tiles of one placement share.
    special_args,
};

/// Input of mapgen_rng_seed().
struct mapgen_rng_seed_options {
    dimension_id dim;
    tripoint_abs_omt omt;
    mapgen_rng_use use;
};

/// A seed for map work at one overmap tile, from the world seed, the map rerolls, the place of the
/// tile and the kind of work. The map of a tile then does not depend on the thread, on the time of
/// the work, or on the client: tiles makes the edge of the loaded area while it draws.
auto mapgen_rng_seed(const mapgen_rng_seed_options& opts) -> unsigned int;

/** Returns true if any on_mapgen_postprocess Lua hooks are registered.
 *  Safe to call from any thread (relaxed atomic load). */
auto mapgen_hooks_registered() -> bool;

/** Push an autonote entry from a worker thread (thread-safe). */
void push_deferred_autonote(deferred_autonote entry);

/**
 * Drain all deferred autonotes and process each on the main thread.
 *
 * Calls set_discovered() and, when AUTO_NOTES / AUTO_NOTES_MAP_EXTRAS are
 * enabled, places the overmap note — identical to what apply_map_extra()
 * would have done inline on the main thread.
 *
 * Must be called on the main thread only (auto_note_settings is not thread-safe).
 * Called by submap_load_manager::update() and map::shift().
 */
void run_deferred_autonotes();
