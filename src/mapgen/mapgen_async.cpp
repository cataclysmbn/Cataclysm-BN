#include "mapgen_async.h"

#include "../overmap/overmapbuffer.h"
#include "auto_note.h"
#include "catalua.h"
#include "catalua/catalua_coord.h"
#include "catalua_sol.h"
#include "catalua_threaded_hooks.h"
#include "color.h"
#include "game.h"
#include "init.h"
#include "map/map.h"
#include "map/mapbuffer_registry.h"
#include "map_extras.h"
#include "mapgen_constructor.h"
#include "math/point.h"
#include "math/rng_seed.h"
#include "options.h"
#include "overmap/overmapbuffer_registry.h"
#include "utils/string_formatter.h"
#include "utils/string_id.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace {

std::mutex g_hook_mutex;
std::vector<deferred_mapgen_hook> g_hooks;

std::mutex g_autonote_mutex;
std::vector<deferred_autonote> g_autonotes;

// Cached flag: are any on_mapgen_postprocess hooks registered (serial OR threaded)?
// Written on the main thread after mod load; read from worker threads.
// Plain std::atomic<bool> — no Android-specific fallback needed
// (the atomic_ref<float> workaround in shadowcasting.cpp does not apply here).
std::atomic<bool> g_has_mapgen_hooks{false};

} // namespace

void push_deferred_mapgen_hook(deferred_mapgen_hook h) {
    // Fast path: skip the lock and the queue entirely when no hooks exist.
    if (!g_has_mapgen_hooks.load(std::memory_order_relaxed)) { return; }

    // Run the threaded hook pre-pass on this worker thread before queuing.
    // The pre-pass is a no-op when no threaded hooks are registered.
    if (cata::has_threaded_mapgen_hooks()) {
        const auto& omt = h.omt_pos;
        h.pre_results =
            cata::run_threaded_hook_pre("on_mapgen_postprocess", [&omt](sol::table& params) {
                params["pos_x"] = omt.raw().x;
                params["pos_y"] = omt.raw().y;
                params["pos_z"] = omt.raw().z;
            });
    }

    std::lock_guard<std::mutex> lk(g_hook_mutex);
    g_hooks.push_back(std::move(h));
}

void refresh_mapgen_postprocess_hook_presence(cata::lua_state& state) {
    g_has_mapgen_hooks
        .store(cata::has_mapgen_postprocess_hooks(state) || cata::has_threaded_mapgen_hooks(),
               std::memory_order_relaxed);
}

auto mapgen_hooks_registered() -> bool {
    return g_has_mapgen_hooks.load(std::memory_order_relaxed);
}

void push_deferred_autonote(deferred_autonote entry) {
    std::lock_guard<std::mutex> lk(g_autonote_mutex);
    g_autonotes.push_back(std::move(entry));
}

void run_deferred_autonotes() {
    std::vector<deferred_autonote> pending;
    {
        std::lock_guard<std::mutex> lk(g_autonote_mutex);
        pending.swap(g_autonotes);
    }
    if (pending.empty()) { return; }

    auto& settings = get_auto_notes_settings();
    const bool notes_active =
        get_option<bool>("AUTO_NOTES") && get_option<bool>("AUTO_NOTES_MAP_EXTRAS");

    std::ranges::for_each(pending, [&](const deferred_autonote& entry) {
        const string_id<map_extra> extra_sid(entry.extra_id);
        settings.set_discovered(extra_sid);

        if (!notes_active || !settings.has_auto_note_enabled(extra_sid)) { return; }

        const map_extra& extra = extra_sid.obj();
        std::string sprite_prefix;
        if (extra.looks_like && !extra.looks_like->empty()) {
            sprite_prefix = "SPRITE:" + *extra.looks_like + ";";
        }
        const std::string mx_note =
            sprite_prefix
            + string_format(
                "%s:%s;<color_yellow>%s</color>: <color_white>%s</color>", extra.get_symbol(),
                get_note_string_from_color(extra.color), extra.name(), extra.description());
        get_overmapbuffer(entry.dim).add_note(entry.omt_pos, mx_note);
    });
}

auto mapgen_rng_seed(const mapgen_rng_seed_options& opts) -> unsigned int {
    return rng_seed({
        .seed = g->get_seed(),
        .attempt = g->get_map_rerolls(),
        .dimension = opts.dim.str(),
        .pos = opts.omt.raw(),
        .purpose = static_cast<int>(opts.use),
    });
}

void run_deferred_mapgen_hooks() {
    // Drain under the lock, then process without holding it.
    std::vector<deferred_mapgen_hook> pending;
    {
        std::lock_guard<std::mutex> lk(g_hook_mutex);
        pending.swap(g_hooks);
    }

    // Fast path: nothing queued.  Skip the Lua state access entirely.
    if (pending.empty()) { return; }

    // Sort by dimension so each batch can reuse one constructor.
    std::ranges::sort(pending, [](const auto& a, const auto& b) { return a.dim < b.dim; });

    // Reuse one constructor per dimension group so the batch function can
    // amortise Lua table allocation and hook-table lookup over all OMTs.
    auto constructor = std::unique_ptr<mapgen_constructor>();
    auto cur_dim = std::optional<dimension_id>();
    std::vector<cata::mapgen_hook_batch_item> batch;
    batch.reserve(pending.size());
    // Run the threaded post-pass for these entries after the serial batch.
    std::vector<const deferred_mapgen_hook*> threaded;

    auto& lua_instance = *DynamicDataLoader::get_instance().lua;
    const auto flush = [&]() {
        if (!batch.empty()) {
            cata::run_on_mapgen_postprocess_hooks_batch(lua_instance, *constructor, batch);
            batch.clear();
        }
        std::ranges::for_each(threaded, [&](const deferred_mapgen_hook* h) {
            constructor->bind_omt_for_hook(h->omt_pos);
            cata::run_threaded_hook_post(lua_instance, h->pre_results, [&](sol::table& params) {
                params["map"] = constructor.get();
                params["omt"] = cata::detail::lua_coords::to_lua(h->omt_pos);
                params["when"] = h->when;
            });
        });
        threaded.clear();
    };

    std::ranges::for_each(pending, [&](const auto& h) {
        if (!cur_dim || h.dim != *cur_dim) {
            flush();
            cur_dim = h.dim;
            constructor = std::make_unique<mapgen_constructor>(MAPBUFFER_REGISTRY.get(h.dim));
        }
        batch.push_back({
            .omt_pos = h.omt_pos,
            .when = h.when,
            .seed = mapgen_rng_seed({.dim = h.dim, .omt = h.omt_pos, .use = mapgen_rng_use::hooks}),
        });
        if (!h.pre_results.empty()) { threaded.push_back(&h); }
    });
    flush();
}
