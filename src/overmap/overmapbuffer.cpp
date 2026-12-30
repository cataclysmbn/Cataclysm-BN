#include "overmapbuffer.h"

#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "character_id.h"
#include "color.h"
#include "coordinates.h"
#include "debug.h"
#include "distribution_grid.h"
#include "filesystem.h"
#include "fluid_grid.h"
#include "game.h"
#include "game_constants.h"
#include "int_id.h"
#include "map/map.h"
#include "map_iterator.h"
#include "mapgen/map_extras.h"
#include "mapgen/mapgen_async.h"
#include "mapgen/mapgendata.h"
#include "math/line.h"
#include "math/rng_scope.h"
#include "math/rng_seed.h"
#include "memory_fast.h"
#include "mongroup.h"
#include "monster.h"
#include "npc.h"
#include "numeric_interval.h"
#include "overmap.h"
#include "overmap_connection.h"
#include "overmap_special.h"
#include "overmap_types.h"
#include "overmapbuffer_registry.h"
#include "popup.h"
#include "profile.h"
#include "replay/replay.h"
#include "rng.h"
#include "simple_pathfinding.h"
#include "thread_pool.h"
#include "translations.h"
#include "utils/batch_turns.h"
#include "utils/string_formatter.h"
#include "utils/string_id.h"
#include "utils/string_utils.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "world.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <climits>
#include <cstdint>
#include <future>
#include <iterator>
#include <list>
#include <map>
#include <optional>
#include <queue>
#include <ranges>
#include <vector>

class map_extra;

template <typename _Mutex> using write_lock = std::unique_lock<_Mutex>;
template <typename _Mutex> using read_lock = std::shared_lock<_Mutex>;

overmapbuffer::overmapbuffer() {}

const city_reference city_reference::invalid{nullptr, tripoint_abs_sm(), -1};

auto city_reference::get_distance_from_bounds() const -> int {
    assert(city != nullptr);
    return distance - coords::map_squares_per(coords::scale::submap) * city->size;
}

omt_find_params::~omt_find_params() = default;

omt_route_params::~omt_route_params() = default;

auto overmapbuffer::get(const point_abs_om& p) -> overmap& {
    {
        read_lock<std::shared_mutex> _l(mutex);
        const auto it = overmaps.find(p);
        if (it != overmaps.end()) { return *it->second.get(); }
    }

    overmap* new_om;
    {
        write_lock<std::shared_mutex> _l(mutex);
        // Search again under write lock: another thread may have inserted while
        // we were waiting to acquire it.
        const auto it = overmaps.find(p);
        if (it != overmaps.end()) { return *it->second.get(); }

        // Insert before populate so that re-entrant calls from populate()
        // (e.g. get_om_global() asking for the owning overmap's own position)
        // find the entry immediately and return rather than recursing infinitely.
        overmaps[p] = std::make_unique<overmap>(p, dimension_id_);
        new_om = overmaps[p].get();
    }
    // Note: fix_mongroups might load other overmaps, so overmaps.back() is not
    // necessarily the overmap at (x,y)
    new_om->populate(dimension_id_);
    fix_mongroups(*new_om);
    fix_nemesis(*new_om);
    fix_npcs(*new_om);

    return *new_om;
}

void overmapbuffer::create_custom_overmap(const point_abs_om& p, overmap_special_batch& specials) {
    overmap* new_om;
    {
        write_lock<std::shared_mutex> _l(mutex);
        overmaps[p] = std::make_unique<overmap>(p, dimension_id_);
        new_om = overmaps[p].get();
    }
    new_om->populate(dimension_id_, specials);
}

namespace {
/// The unique specials that the overmap on this worker places, while generate() runs it.
thread_local auto* worker_unique_specials = static_cast<std::unordered_set<overmap_special_id>*>(
    nullptr);
} // namespace

void overmapbuffer::generate(const std::vector<point_abs_om>& locs) {
    // The result must not depend on the timing of the workers. Each worker sees only the overmaps
    // and the unique specials from before this call, and keeps its own unique specials. This
    // thread then adds the overmaps in the order of `locs`.
    struct generated {
        std::unique_ptr<overmap> om;
        std::unordered_set<overmap_special_id> unique_specials;
    };
    struct pending {
        point_abs_om loc;
        std::future<generated> future;
    };
    std::vector<pending> futures;
    futures.reserve(locs.size());

    for (const point_abs_om& loc : locs) {
        {
            std::shared_lock lock(mutex);
            if (overmaps.count(loc)) { continue; }
        }
        // Capture loc by value — [&] would reference the loop variable, which
        // advances each iteration, creating a latent race if threads outlive the loop.
        auto dim_id = dimension_id_;
        futures.push_back(
            {loc, get_thread_pool().submit_returning([loc, dim_id] {
                 auto result =
                     generated{.om = std::make_unique<overmap>(loc, dim_id), .unique_specials = {}};
                 worker_unique_specials = &result.unique_specials;
                 const auto reset = on_out_of_scope([] { worker_unique_specials = nullptr; });
                 result.om->populate(dim_id);
                 return result;
             })});
    }

    auto popup = make_shared_fast<throbber_popup>(_("Please wait..."));
    for (auto& p : futures) {
        while (p.future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready) {
            popup->refresh();
        }
    }
    for (auto& p : futures) {
        auto result = p.future.get();
        // An earlier overmap in `locs` placed one of the same unique specials. Generate this one
        // again here, where it sees the specials of the earlier overmaps.
        if (std::ranges::any_of(result.unique_specials, [this](const auto& id) {
                return contains_unique_special(id);
            })) {
            get(p.loc);
            continue;
        }
        const auto [it, inserted] = [&] {
            const auto _l = write_lock<std::shared_mutex>(mutex);
            return overmaps.emplace(p.loc, std::move(result.om));
        }();
        auto* const om_ptr = it->second.get();
        // Run fix passes after releasing the write lock.
        // fix_mongroups / fix_nemesis / fix_npcs all call get() or has(),
        // which acquire the mutex themselves.  Holding the write lock here
        // causes same-thread deadlock on the non-recursive std::shared_mutex.
        //
        // Only run if we won the insertion race.  If another path (e.g.
        // get() called from a neighbour's fix_nemesis) already inserted
        // this overmap, it already ran the fix passes; running them again
        // can corrupt mongroup data for the already-fixed entry.
        if (inserted) {
            placed_unique_specials
                .insert(result.unique_specials.begin(), result.unique_specials.end());
            fix_mongroups(*om_ptr);
            fix_nemesis(*om_ptr);
            fix_npcs(*om_ptr);
        }
    }
}

void overmapbuffer::fix_mongroups(overmap& new_overmap) {
    for (auto it = new_overmap.zg.begin(); it != new_overmap.zg.end();) {
        auto& mg = it->second;
        // spawn related code simply sets population to 0 when they have been
        // transformed into spawn points on a submap, the group can then be removed
        if (mg.empty()) {
            new_overmap.zg.erase(it++);
            continue;
        }
        const auto proj = project_remain<coords::om>(mg.abs_pos);
        // Inside the bounds of the overmap?
        if (proj.quotient == new_overmap.pos()) {
            ++it;
            continue;
        }
        if (!has(proj.quotient)) {
            // Don't generate new overmaps, as this can be called from the
            // overmap-generating code.
            ++it;
            continue;
        }
        overmap& om = get(proj.quotient);
        om.add_mon_group(mg);
        new_overmap.zg.erase(it++);
    }
}

void overmapbuffer::fix_nemesis(overmap& new_overmap) {
    for (auto it = new_overmap.zg.begin(); it != new_overmap.zg.end();) {
        mongroup& mg = it->second;

        if (mg.horde_behaviour != "nemesis") {
            ++it;
            continue;
        }
        const auto proj = project_remain<coords::om>(mg.abs_pos);

        if (proj.quotient == new_overmap.pos()) {
            ++it;
            continue;
        }

        overmap& om = get(proj.quotient);
        om.add_mon_group(mg);
        new_overmap.zg.erase(it++);
        break;
    }
}

void overmapbuffer::fix_npcs(overmap& new_overmap) {
    // First step: move all npcs that are located outside of the given overmap
    // into a separate container. After that loop, new_overmap.npcs is no
    // accessed anymore!
    decltype(overmap::npcs) to_relocate;
    for (auto it = new_overmap.npcs.begin(); it != new_overmap.npcs.end();) {
        npc& np = **it;
        const tripoint_abs_omt npc_omt_pos = np.abs_omt_pos();
        const point_abs_om npc_om_pos = project_to<coords::om>(npc_omt_pos.xy());
        const point_abs_om loc = new_overmap.pos();
        if (npc_om_pos == loc) {
            // Nothing to do
            ++it;
            continue;
        }
        to_relocate.push_back(*it);
        it = new_overmap.npcs.erase(it);
    }
    // Second step: put them back where they belong. This step involves loading
    // new overmaps (via `get`), which does in turn call this function for the
    // newly loaded overmaps. This in turn may move NPCs from the second overmap
    // back into the first overmap. This messes up the iteration of it. The
    // iteration is therefore done in a separate step above (which does *not*
    // involve loading new overmaps).
    for (auto& ptr : to_relocate) {
        npc& np = *ptr;
        const tripoint_abs_omt npc_omt_pos = np.abs_omt_pos();
        const point_abs_om npc_om_pos = project_to<coords::om>(npc_omt_pos.xy());
        const point_abs_om loc = new_overmap.pos();
        if (!has(npc_om_pos)) {
            // This can't really happen without save editing
            // We have no sane option here, just place the NPC on the edge
            debugmsg("NPC %s is out of bounds, on non-generated overmap %s", np.name,
                     loc.to_string());
            point_abs_sm npc_sm = project_to<coords::sm>(npc_om_pos);
            point_abs_sm min = project_to<coords::sm>(loc);
            point_abs_sm max = project_to<coords::sm>(loc + point_south_east) - point_south_east;
            npc_sm.x() = clamp(npc_sm.x(), min.x(), max.x());
            npc_sm.y() = clamp(npc_sm.y(), min.y(), max.y());
            np.spawn_at_sm(tripoint_abs_sm(npc_sm, np.bub_pos().z()));
            new_overmap.npcs.push_back(ptr);
            continue;
        }

        // Simplest case: just move the pointer
        get(npc_om_pos).insert_npc(ptr);
    }
}

auto overmapbuffer::save(const dimension_id& dim_id) -> void {
    // Save the overmaps in parallel on the thread pool. Each overmap writes to its own files.
    // This may throw io errors from std::ofstream.
    const auto loaded = loaded_overmaps();
    parallel_for(0, static_cast<int>(loaded.size()), [&](int i) { loaded[i]->save(dim_id); });
}

auto overmapbuffer::loaded_overmaps() -> std::vector<overmap*> {
    const auto _l = read_lock<std::shared_mutex>(mutex);
    return overmaps | std::views::values | std::views::transform(&std::unique_ptr<overmap>::get)
         | std::ranges::to<std::vector>();
}

void overmapbuffer::clear() {
    write_lock<std::shared_mutex> _l(mutex);

    overmaps.clear();
    known_non_existing.clear();
    placed_unique_specials.clear();
    pocket_info_.reset();
    fluid_grid::clear();
}

auto overmapbuffer::get_settings(const tripoint_abs_omt& p) -> const regional_settings& {
    overmap* om = get_om_global(p).om;
    return om->get_settings();
}

void overmapbuffer::add_note(const tripoint_abs_omt& p, const std::string& message) {
    overmap_with_local_coords om_loc = get_om_global(p);
    auto lk = std::lock_guard(extras_mutex_);
    om_loc.om->add_note(om_loc.local, message);
}

void overmapbuffer::delete_note(const tripoint_abs_omt& p) {
    if (has_note(p)) {
        overmap_with_local_coords om_loc = get_om_global(p);
        om_loc.om->delete_note(om_loc.local);
    }
}

void overmapbuffer::mark_note_dangerous(const tripoint_abs_omt& p, int radius, bool is_dangerous) {
    if (has_note(p)) {
        overmap_with_local_coords om_loc = get_om_global(p);
        om_loc.om->mark_note_dangerous(om_loc.local, radius, is_dangerous);
    }
}

void overmapbuffer::add_extra(const tripoint_abs_omt& p, const string_id<map_extra>& id) {
    // get_om_global acquires+releases mutex internally; acquire extras_mutex_ afterwards
    // so generation workers can add extras concurrently without deadlocking on mutex.
    overmap_with_local_coords om_loc = get_om_global(p);
    auto lk = std::lock_guard(extras_mutex_);
    om_loc.om->add_extra(om_loc.local, id);
}

void overmapbuffer::delete_extra(const tripoint_abs_omt& p) {
    // Consolidate the has_extra check and the delete under a single extras_mutex_ acquisition
    // to avoid a TOCTOU window between the check and the erase.
    const overmap_with_local_coords om_loc = get_existing_om_global(p);
    if (!om_loc) { return; }
    auto lk = std::lock_guard(extras_mutex_);
    if (om_loc.om->has_extra(om_loc.local)) { om_loc.om->delete_extra(om_loc.local); }
}

auto overmapbuffer::get_existing(const point_abs_om& p) -> overmap* {
    {
        read_lock<std::shared_mutex> _l(mutex);
        const auto it = overmaps.find(p);
        if (it != overmaps.end()) { return it->second.get(); }

        if (known_non_existing.contains(p)) {
            // This overmap does not exist on disk (this has already been
            // checked in a previous call of this function).
            return nullptr;
        }
    }
    if (g->get_active_world() && g->get_active_world()->overmap_exists(p)) {
        // File exists, load it normally (the get function
        // indirectly call overmap::open to do so).
        return &get(p);
    }
    // File does not exist (or not readable which is essentially
    // the same for our usage). A second call of this function with
    // the same coordinates will not check the file system, and
    // return early.
    // If the overmap had been created in the mean time, the previous
    // loop would have found and returned it.
    {
        write_lock<std::shared_mutex> _l(mutex);
        known_non_existing.insert(p);
    }
    return nullptr;
}

auto overmapbuffer::has(const point_abs_om& p) -> bool { return get_existing(p) != nullptr; }

auto overmapbuffer::get_om_global(const point_abs_omt& p) -> overmap_with_local_coords {
    return get_om_global(tripoint_abs_omt(p, 0));
}

auto overmapbuffer::get_om_global(const tripoint_abs_omt& p) -> overmap_with_local_coords {
    point_abs_om om_pos;
    point_om_omt local;
    std::tie(om_pos, local) = project_remain<coords::om>(p.xy());
    overmap* om = &get(om_pos);
    return {om, tripoint_om_omt(local, p.z())};
}

auto overmapbuffer::get_existing_om_global(const point_abs_omt& p) -> overmap_with_local_coords {
    return get_existing_om_global(tripoint_abs_omt(p, 0));
}

auto overmapbuffer::get_existing_om_global(const tripoint_abs_omt& p) -> overmap_with_local_coords {
    point_abs_om om_pos;
    point_om_omt local;
    std::tie(om_pos, local) = project_remain<coords::om>(p.xy());
    overmap* om = get_existing(om_pos);
    if (om == nullptr) { return overmap_with_local_coords{nullptr, tripoint_om_omt()}; }

    return overmap_with_local_coords{om, tripoint_om_omt(local, p.z())};
}

auto overmapbuffer::is_omt_generated(const tripoint_abs_omt& loc) -> bool {
    if (overmap_with_local_coords om_loc = get_existing_om_global(loc)) {
        return om_loc.om->is_omt_generated(om_loc.local);
    }

    // If the overmap doesn't exist, then for sure the local mapgen
    // hasn't happened.
    return false;
}

auto overmapbuffer::has_note(const tripoint_abs_omt& p) -> bool {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->has_note(om_loc.local);
    }
    return false;
}

auto overmapbuffer::has_note_with_danger_radius(const tripoint_abs_omt& p) -> std::optional<int> {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->has_note_with_danger_radius(om_loc.local);
    }
    return std::nullopt;
}

auto overmapbuffer::is_marked_dangerous(const tripoint_abs_omt& p) -> bool {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->is_marked_dangerous(om_loc.local);
    }
    return false;
}

auto overmapbuffer::note(const tripoint_abs_omt& p) -> const std::string& {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->note(om_loc.local);
    }
    static const std::string empty_string;
    return empty_string;
}

auto overmapbuffer::has_extra(const tripoint_abs_omt& p) -> bool {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        auto lk = std::lock_guard(extras_mutex_);
        return om_loc.om->has_extra(om_loc.local);
    }
    return false;
}

auto overmapbuffer::extra(const tripoint_abs_omt& p) -> const string_id<map_extra>& {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        auto lk = std::lock_guard(extras_mutex_);
        return om_loc.om->extra(om_loc.local);
    }
    static const string_id<map_extra> id;
    return id;
}

auto overmapbuffer::is_explored(const tripoint_abs_omt& p) -> bool {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->is_explored(om_loc.local);
    }
    return false;
}

void overmapbuffer::toggle_explored(const tripoint_abs_omt& p) {
    const overmap_with_local_coords om_loc = get_om_global(p);
    om_loc.om->explored(om_loc.local) = !om_loc.om->explored(om_loc.local);
}

auto overmapbuffer::is_path(const tripoint_abs_omt& p) -> bool {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->is_path(om_loc.local);
    }
    return false;
}

void overmapbuffer::toggle_path(const tripoint_abs_omt& p) {
    const overmap_with_local_coords om_loc = get_om_global(p);
    om_loc.om->path(om_loc.local) = !om_loc.om->path(om_loc.local);
}

auto overmapbuffer::has_horde(const tripoint_abs_omt& p) -> bool {
    for (const auto& m : monsters_at(p)) {
        if (m->horde) { return true; }
    }

    return false;
}

auto overmapbuffer::get_horde_size(const tripoint_abs_omt& p) -> int {
    int horde_size = 0;
    for (const auto& m : monsters_at(p)) {
        if (m->horde) {
            if (!m->monsters.empty()) {
                horde_size += m->monsters.size();
            } else {
                // We don't know how large this will actually be, because
                // population "1" can still result in a zombie pack.
                // So we double the population as an estimate to make
                // hordes more likely to be visible on the overmap.
                horde_size += m->population * 2;
            }
        }
    }

    return horde_size;
}

auto overmapbuffer::has_vehicle(const tripoint_abs_omt& p) -> bool {
    if (p.z()) { return false; }

    const overmap_with_local_coords om_loc = get_existing_om_global(p);
    if (!om_loc) { return false; }

    for (const auto& v : om_loc.om->vehicles) {
        if (v.second.p == om_loc.local.xy()) { return true; }
    }

    return false;
}

auto overmapbuffer::get_vehicle(const tripoint_abs_omt& p) -> std::vector<om_vehicle> {
    std::vector<om_vehicle> result;
    if (p.z() != 0) { return result; }
    const overmap_with_local_coords om_loc = get_existing_om_global(p);
    if (!om_loc) { return result; }
    for (const auto& ov : om_loc.om->vehicles) {
        if (ov.second.p == om_loc.local.xy()) { result.push_back(ov.second); }
    }
    return result;
}

void overmapbuffer::signal_hordes(const tripoint_abs_sm& center, const int sig_power) {
    const auto radius = sig_power;
    for (auto& om : get_overmaps_near(center, radius)) { om->signal_hordes(center, sig_power); }
}

void overmapbuffer::signal_nemesis(const tripoint_abs_sm p) {
    for (std::pair<const point_abs_om, std::unique_ptr<overmap>>& omp : overmaps) {
        omp.second->signal_nemesis(p);
    }
}

void overmapbuffer::process_mongroups() {
    ZoneScoped;
    // arbitrary radius to include nearby overmaps (aside from the current one)
    const auto radius = g_mapsize * 2;
    // TODO: fix point types
    const tripoint_abs_sm center(get_player_character().abs_sm_pos());
    for (auto& om : get_overmaps_near(center, radius)) { om->process_mongroups(); }
}

void overmapbuffer::move_hordes() {
    ZoneScoped;

    // arbitrary radius to include nearby overmaps (aside from the current one)
    const auto radius = g_mapsize * 2;
    // TODO: fix point types
    const tripoint_abs_sm center(get_player_character().abs_sm_pos());
    auto overmaps = get_overmaps_near(center, radius);
    std::ranges::for_each(overmaps, [](overmap* om) { om->move_hordes(); });
    std::ranges::for_each(overmaps, [this](overmap* om) { fix_mongroups(*om); });
}

void overmapbuffer::add_nemesis(const tripoint_abs_omt& p) {
    const tripoint_abs_om loc = project_to<coords::om>(p);
    overmap& om = get(loc.xy());
    om.place_nemesis(p);
}

void overmapbuffer::move_nemesis() {
    auto overmap_ptrs = std::vector<overmap*>{};
    overmap_ptrs.reserve(overmaps.size());
    std::ranges::transform(
        overmaps | std::views::values, std::back_inserter(overmap_ptrs),
        [](const std::unique_ptr<overmap>& om) -> overmap* { return om.get(); });
    std::ranges::for_each(overmap_ptrs, [](overmap* om) { om->move_nemesis(); });
    std::ranges::for_each(overmap_ptrs, [this](overmap* om) { fix_nemesis(*om); });
}

void overmapbuffer::remove_nemesis() {
    for (std::pair<const point_abs_om, std::unique_ptr<overmap>>& omp : overmaps) {
        const bool nemesis_removed = omp.second->remove_nemesis();
        if (nemesis_removed) { break; }
    }
}

auto overmapbuffer::create_horde(const mongroup& group) -> mongroup* {
    const auto proj = project_remain<coords::om>(group.abs_pos);

    overmap& om = get(proj.quotient);
    auto copy = group;
    copy.abs_pos = group.abs_pos;

    if (copy.radius == 1) {
        auto inserted = om.zg.emplace(proj.remainder_tripoint, copy);
        return &inserted->second;
    }

    om.add_mon_group(copy);

    auto groups_range = om.zg.equal_range(proj.remainder_tripoint);
    auto match = std::ranges::find_if(
        std::ranges::subrange(groups_range.first, groups_range.second), [&](const auto& entry) {
            const mongroup& stored = entry.second;
            return !stored.empty() && stored.abs_pos == copy.abs_pos && stored.type == copy.type
                && stored.horde == copy.horde;
        });
    return match == groups_range.second ? nullptr : &match->second;
}

auto overmapbuffer::monsters_at(const tripoint_abs_omt& p) -> std::vector<mongroup*> {
    // (x,y) are overmap terrain coordinates, they spawn 2x2 submaps,
    // but monster groups are defined with submap coordinates.
    tripoint_abs_sm p_sm = project_to<coords::sm>(p);
    std::vector<mongroup*> result;
    for (point offset :
         std::array<point, 4>{{{point_zero}, {point_south}, {point_east}, {point_south_east}}}) {
        std::vector<mongroup*> tmp = groups_at(p_sm + offset);
        result.insert(result.end(), tmp.begin(), tmp.end());
    }
    return result;
}

auto overmapbuffer::groups_at(const tripoint_abs_sm& p) -> std::vector<mongroup*> {
    std::vector<mongroup*> result;
    point_om_sm sm_within_om;
    point_abs_om omp;
    std::tie(omp, sm_within_om) = project_remain<coords::om>(p.xy());
    if (!has(omp)) { return result; }
    overmap& om = get(omp);
    auto groups_range = om.zg.equal_range(tripoint_om_sm(sm_within_om, p.z()));
    for (auto it = groups_range.first; it != groups_range.second; ++it) {
        mongroup& mg = it->second;
        if (mg.empty()) { continue; }
        result.push_back(&mg);
    }
    return result;
}

auto overmapbuffer::scents_near(const tripoint_abs_omt& origin)
    -> std::array<std::array<scent_trace, 3>, 3> {
    std::array<std::array<scent_trace, 3>, 3> found_traces;

    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            tripoint_abs_omt iter = origin + point(x, y);
            found_traces[x + 1][y + 1] = scent_at(iter);
        }
    }

    return found_traces;
}

auto overmapbuffer::scent_at(const tripoint_abs_omt& p) -> scent_trace {
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->scent_at(p);
    }
    return scent_trace();
}

void overmapbuffer::set_scent(const tripoint_abs_omt& loc, int strength) {
    const overmap_with_local_coords om_loc = get_om_global(loc);
    scent_trace new_scent(calendar::turn, strength);
    om_loc.om->set_scent(loc, new_scent);
}

void overmapbuffer::move_vehicle(vehicle* veh, const point_abs_omt& old_omt) {
    const point_abs_omt new_omt = project_to<coords::omt>(veh->abs_ms_location().xy());
    const overmap_with_local_coords old_om_loc = get_om_global(old_omt);
    const overmap_with_local_coords new_om_loc = get_om_global(new_omt);
    if (old_om_loc.om == new_om_loc.om) {
        new_om_loc.om->vehicles[veh->om_id].p = new_om_loc.local.xy();
    } else {
        old_om_loc.om->vehicles.erase(veh->om_id);
        add_vehicle(veh);
    }
}

void overmapbuffer::remove_vehicle(const vehicle* veh) {
    const tripoint_abs_omt omt = project_to<coords::omt>(veh->abs_ms_location());
    const overmap_with_local_coords om_loc = get_existing_om_global(omt);
    if (!om_loc.om) {
        debugmsg("Can't find overmap for vehicle at %s", omt.to_string());
        return;
    }
    om_loc.om->vehicles.erase(veh->om_id);
}

void overmapbuffer::add_vehicle(vehicle* veh) {
    const tripoint_abs_omt omt = project_to<coords::omt>(veh->abs_ms_location());
    const overmap_with_local_coords om_loc = get_existing_om_global(omt);
    if (!om_loc.om) {
        debugmsg("Can't find overmap for vehicle at %s", omt.to_string());
        return;
    }
    int id = om_loc.om->vehicles.size() + 1;
    // this *should* be unique but just in case
    while (om_loc.om->vehicles.contains(id)) { id++; }
    om_vehicle& tracked_veh = om_loc.om->vehicles[id];
    tracked_veh.p = om_loc.local.xy();
    tracked_veh.name = veh->name;
    veh->om_id = id;
}

void overmapbuffer::set_pocket_info(const pocket_dimension_data& info) {
    pocket_info_ = info;
    bounds_oter_id_ = info.bounds.boundary_overmap_terrain.id();
}

void overmapbuffer::clear_pocket_info() { pocket_info_.reset(); }

auto overmapbuffer::seen(const tripoint_abs_omt& p) -> bool {
    if (pocket_info_ && !pocket_info_->bounds.contains(p)) { return true; }
    if (const overmap_with_local_coords om_loc = get_existing_om_global(p)) {
        return om_loc.om->seen(om_loc.local);
    }
    return false;
}

void overmapbuffer::set_seen(const tripoint_abs_omt& p, bool seen) {
    const overmap_with_local_coords om_loc = get_om_global(p);
    auto& seen_flag = om_loc.om->seen(om_loc.local);
    // Check the seen flag first: most tiles are already seen, and the terrain match is slow.
    if (!seen_flag && is_ot_match("empty_rock", ter(p), ot_match_type::type)) {
        om_loc.om->spawn_ores(p);
    }
    seen_flag = seen;
}

auto overmapbuffer::ter(const tripoint_abs_omt& p) -> const oter_id& {
    if (pocket_info_ && !pocket_info_->bounds.contains(p)) { return bounds_oter_id_; }
    const overmap_with_local_coords om_loc = get_om_global(p);
    return om_loc.om->ter(om_loc.local);
}

auto overmapbuffer::ter_existing(const tripoint_abs_omt& p) -> const oter_id& {
    if (pocket_info_ && !pocket_info_->bounds.contains(p)) { return bounds_oter_id_; }
    static const oter_id ot_null;
    const overmap_with_local_coords om_loc = get_existing_om_global(p);
    if (!om_loc.om) { return ot_null; }
    return om_loc.om->ter(om_loc.local);
}

void overmapbuffer::ter_set(const tripoint_abs_omt& p, const oter_id& id) {
    const overmap_with_local_coords om_loc = get_om_global(p);
    return om_loc.om->ter_set(om_loc.local, id);
}

auto overmapbuffer::join_used_at(const std::pair<tripoint_abs_omt, cube_direction>& p)
    -> std::string* {
    const overmap_with_local_coords om_loc = get_om_global(p.first);
    return om_loc.om->join_used_at({om_loc.local, p.second});
}

auto overmapbuffer::mapgen_args(const tripoint_abs_omt& p) -> std::optional<mapgen_arguments>* {
    const overmap_with_local_coords om_loc = get_om_global(p);
    return om_loc.om->mapgen_args(om_loc.local);
}

auto overmapbuffer::get_or_init_mapgen_args(
    const tripoint_abs_omt& p, const mapgendata& md, const std::string& terrain_type_id)
    -> std::optional<mapgen_arguments> {
    const overmap_with_local_coords om_loc = get_om_global(p);
    const auto slot = om_loc.om->get_mapgen_args_slot(om_loc.local);
    if (!slot) { return std::nullopt; }

    // Lock-free fast path: args already initialized.
    // acquire ordering ensures we see all writes made before the release store below.
#if defined(__cpp_lib_atomic_ref)
    const bool already_init =
        std::atomic_ref<char>(*slot.init_flag).load(std::memory_order_acquire) != 0;
#else
    const bool already_init = __atomic_load_n(slot.init_flag, __ATOMIC_ACQUIRE) != 0;
#endif
    if (already_init) { return *slot.args; }

    // Slow path: first generation from this special — initialize under mutex.
    auto lk = std::lock_guard(mapgen_args_mutex_);
#if defined(__cpp_lib_atomic_ref)
    const bool still_uninit =
        std::atomic_ref<char>(*slot.init_flag).load(std::memory_order_relaxed) == 0;
#else
    const bool still_uninit = __atomic_load_n(slot.init_flag, __ATOMIC_RELAXED) == 0;
#endif
    if (still_uninit) {
        const std::optional<overmap_special_id> s = om_loc.om->overmap_special_at(om_loc.local);
        if (!s) {
            debugmsg("mapgen params expected but no overmap special found for terrain %s",
                     terrain_type_id);
            return std::nullopt;
        }
        // The first tile of the placement to generate makes the arguments of all its tiles, so
        // draw them from a seed of the placement: its overmap and its index in the storage.
        const auto scope = rng_scope(rng_seed({
            .seed = g->get_seed(),
            .attempt = g->get_map_rerolls(),
            .dimension = dimension_id_.str(),
            .pos = tripoint(om_loc.om->pos().raw(),
                            static_cast<int>(slot.args - om_loc.om->mapgen_arg_storage.data())),
            .purpose = static_cast<int>(mapgen_rng_use::special_args),
        }));
        *slot.args = (**s).get_args(md);
#if defined(__cpp_lib_atomic_ref)
        std::atomic_ref<char>(*slot.init_flag).store(1, std::memory_order_release);
#else
        __atomic_store_n(slot.init_flag, static_cast<char>(1), __ATOMIC_RELEASE);
#endif
    }
    return *slot.args;
}

auto overmapbuffer::reveal(const point_abs_omt& center, int radius, int z) -> bool {
    return reveal(tripoint_abs_omt(center, z), radius);
}

auto overmapbuffer::reveal(const tripoint_abs_omt& center, int radius) -> bool {
    return reveal(center, radius, [](const oter_id&) { return true; });
}

auto overmapbuffer::reveal(
    const tripoint_abs_omt& center, int radius, const std::function<bool(const oter_id&)>& filter)
    -> bool {
    int radius_squared = radius * radius;
    bool result = false;
    for (int i = -radius; i <= radius; i++) {
        for (int j = -radius; j <= radius; j++) {
            const tripoint_abs_omt p = center + point(i, j);
            if (seen(p)) { continue; }
            if (trigdist && i * i + j * j > radius_squared) { continue; }
            if (!filter(ter(p))) { continue; }
            result = true;
            set_seen(p, true);
        }
    }
    return result;
}

auto overmap_path_params::for_player() -> overmap_path_params {
    overmap_path_params ret;
    ret.road_cost = 10;
    ret.dirt_road_cost = 10;
    ret.field_cost = 15;
    ret.trail_cost = 18;
    ret.shore_cost = 20;
    ret.small_building_cost = 20;
    ret.forest_cost = 30;
    ret.swamp_cost = 100;
    ret.other_cost = 30;
    ret.extra_cost = extra_mode_code::on_foot;
    return ret;
}

auto overmap_path_params::for_npc() -> overmap_path_params {
    overmap_path_params ret = overmap_path_params::for_player();
    ret.only_known_by_player = false;
    ret.avoid_danger = false;
    return ret;
}

auto overmap_path_params::for_land_vehicle(float offroad_coeff, bool tiny, bool amphibious)
    -> overmap_path_params {
    const bool can_offroad = offroad_coeff >= 0.05;
    overmap_path_params ret;
    ret.road_cost = 10;
    ret.field_cost = can_offroad ? std::lround(15 / std::min(1.0f, offroad_coeff)) : -1;
    ret.dirt_road_cost = ret.field_cost;
    ret.forest_cost = -1;
    ret.small_building_cost = (can_offroad && tiny) ? ret.field_cost + 30 : -1;
    ret.swamp_cost = -1;
    ret.trail_cost = (can_offroad && tiny) ? ret.field_cost + 10 : -1;
    if (amphibious) {
        const overmap_path_params boat_params = overmap_path_params::for_watercraft();
        ret.water_cost = boat_params.water_cost;
        ret.shore_cost = boat_params.shore_cost;
    }
    ret.extra_cost = extra_mode_code::land_vehicle;
    return ret;
}

auto overmap_path_params::for_watercraft() -> overmap_path_params {
    overmap_path_params ret;
    ret.water_cost = 10;
    ret.shore_cost = 20;
    ret.extra_cost = extra_mode_code::land_vehicle; // Don't think any map extras spawn on water
                                                    // atm, so...
    return ret;
}

auto overmap_path_params::for_aircraft() -> overmap_path_params {
    overmap_path_params ret;
    ret.air_cost = 10;
    return ret;
}

static auto get_terrain_cost(
    const tripoint_abs_omt& omt_pos, const overmap_path_params& params, overmapbuffer& omb) -> int {
    if (params.only_known_by_player && !omb.seen(omt_pos)) { return -1; }
    if (params.avoid_danger && omb.is_marked_dangerous(omt_pos)) { return -1; }
    return omb.travel_terrain_cost(omt_pos, params);
}

auto overmapbuffer::travel_terrain_cost(
    const tripoint_abs_omt& omt_pos, const overmap_path_params& params) -> int {
    const oter_id& oter = ter_existing(omt_pos);
    if (is_ot_match("road", oter, ot_match_type::type)
        || is_ot_match("bridge", oter, ot_match_type::type)
        || is_ot_match("bridge_road", oter, ot_match_type::type)
        || is_ot_match("bridgehead_ground", oter, ot_match_type::type)
        || is_ot_match("bridgehead_ramp", oter, ot_match_type::type)
        || is_ot_match("road_nesw_manhole", oter, ot_match_type::type) || is_path(omt_pos)) {
        return params.road_cost;
    } else if (is_ot_match("field", oter, ot_match_type::type)) {
        return params.field_cost;
    } else if (
        is_ot_match("rural_road", oter, ot_match_type::prefix)
        || is_ot_match("dirt_road", oter, ot_match_type::prefix)
        || is_ot_match("subway", oter, ot_match_type::type)
        || is_ot_match("lab_subway", oter, ot_match_type::type)) {
        return params.dirt_road_cost;
    } else if (is_ot_match("forest_trail", oter, ot_match_type::type)) {
        return params.trail_cost;
    } else if (is_ot_match("forest_water", oter, ot_match_type::type)) {
        return params.swamp_cost;
    } else if (is_ot_match("river", oter, ot_match_type::prefix)
               || is_ot_match("lake", oter, ot_match_type::prefix)) {
        if (is_ot_match("river_center", oter, ot_match_type::type)
            || is_ot_match("lake_surface", oter, ot_match_type::type)) {
            return params.water_cost;
        } else {
            return params.shore_cost;
        }
    } else if (is_ot_match("bridge_under", oter, ot_match_type::type)) {
        return params.water_cost;
    } else if (is_ot_match("open_air", oter, ot_match_type::type)) {
        return params.air_cost;
    } else if (is_ot_match("forest", oter, ot_match_type::type)) {
        return params.forest_cost;
    } else if (
        is_ot_match("empty_rock", oter, ot_match_type::type)
        || is_ot_match("deep_rock", oter, ot_match_type::type)
        || is_ot_match("solid_earth", oter, ot_match_type::type)
        || is_ot_match("microlab_rock_border", oter, ot_match_type::type)) {
        return -1;
    } else {
        return params.other_cost;
    }
}

static auto get_extra_cost(
    const tripoint_abs_omt& omt_pos, const overmap_path_params& params, overmapbuffer& omb) -> int {
    if (params.extra_cost == extra_mode_code::none) { return 0; }
    const auto id = omb.extra(omt_pos);
    if (id.is_null() || !id.is_valid()) { return 0; }
    const auto& cost = id.obj().pathing_cost;
    return params.extra_cost == extra_mode_code::on_foot ? cost.on_foot : cost.land_vehicle;
}

static auto is_ramp(const tripoint_abs_omt& omt_pos, overmapbuffer& omb) -> bool {
    const oter_id& oter = omb.ter_existing(omt_pos);
    return is_ot_match("bridgehead_ground", oter, ot_match_type::type)
        || is_ot_match("bridgehead_ramp", oter, ot_match_type::type);
}

auto overmapbuffer::get_travel_path(
    const tripoint_abs_omt& src, const tripoint_abs_omt& dest, overmap_path_params params)
    -> std::vector<tripoint_abs_omt> {
    if (src == overmap::invalid_tripoint || dest == overmap::invalid_tripoint) { return {}; }

    const pf::omt_scoring_fn estimate = [&](tripoint_abs_omt pos) {
        const int terrain_cost = pos == src ? 0 : get_terrain_cost(pos, params, *this);
        if (terrain_cost < 0) { return pf::omt_score::rejected; }
        // Destination has no cost so the player can still deliberately travel onto an extra
        const auto extra_cost = pos == src || pos == dest ? 0 : get_extra_cost(pos, params, *this);
        if (extra_cost < 0) { return pf::omt_score::rejected; }
        return pf::omt_score(terrain_cost + extra_cost, is_ramp(pos, *this));
    };

    constexpr int radius = 4 * OMAPX; // radius of search in OMTs = 4 overmaps
    const pf::simple_path<tripoint_abs_omt> path =
        pf::find_overmap_path(src, dest, radius, estimate);
    return path.points;
}

auto overmapbuffer::reveal_route(
    const tripoint_abs_omt& source, const tripoint_abs_omt& dest, const omt_route_params& params)
    -> bool {
    // Maximal radius of search (in overmaps)
    static const int RADIUS = 4;
    // half-size of the area to search in
    static const point_rel_omt O(RADIUS * OMAPX, RADIUS * OMAPY);

    if (source == overmap::invalid_tripoint || dest == overmap::invalid_tripoint) { return false; }

    // Local source - center of the local area
    const point_rel_omt start(O);
    // To convert local coordinates to global ones
    const tripoint_abs_omt base = source - start;
    // Local destination - relative to base
    const point_rel_omt finish = (dest - base).xy();

    const auto get_ter_at = [&](const point_rel_omt& p) { return ter(base + p); };

    const oter_id oter = get_ter_at(start);
    const auto connection = overmap_connections::guess_for(oter);

    if (!connection) { return false; }

    const pf::two_node_scoring_fn<point_rel_omt> estimate =
        [&](pf::directed_node<point_rel_omt> cur, std::optional<pf::directed_node<point_rel_omt>>) {
            int cost = 0;
            const oter_id oter = get_ter_at(cur.pos);
            if (!connection->has(oter)) {
                if (params.road_only) { return pf::node_score::rejected; }
                if (is_river(oter)) {
                    return pf::node_score::rejected; // Can't walk on water
                }
                // Allow going slightly off-road to overcome small obstacles (e.g. craters),
                // but heavily penalize that to make roads preferable
                cost = 250;
            }
            return pf::node_score(cost, manhattan_dist(finish, cur.pos));
        };

    // TODO: use overmapbuffer::get_travel_path() with appropriate params instead
    // TODO: tick params.popup
    const auto path = pf::greedy_path(start, finish, O * 2, estimate);

    for (const auto& node : path.nodes) { reveal(base + node.pos, params.radius); }
    return !path.nodes.empty();
}

auto overmapbuffer::check_ot_existing(
    const std::string& type, ot_match_type match_type, const tripoint_abs_omt& loc) -> bool {
    const overmap_with_local_coords om_loc = get_existing_om_global(loc);
    if (!om_loc) { return false; }
    return om_loc.om->check_ot(type, match_type, om_loc.local);
}

auto overmapbuffer::check_overmap_special_type_existing(
    const overmap_special_id& id, const tripoint_abs_omt& loc) -> bool {
    const overmap_with_local_coords om_loc = get_existing_om_global(loc);
    if (!om_loc) { return false; }
    return om_loc.om->check_overmap_special_type(id, om_loc.local);
}

auto overmapbuffer::overmap_special_at(const tripoint_abs_omt& loc)
    -> std::optional<overmap_special_id> {
    const overmap_with_local_coords om_loc = get_om_global(loc);
    return om_loc.om->overmap_special_at(om_loc.local);
}

auto overmapbuffer::check_ot(
    const std::string& type, ot_match_type match_type, const tripoint_abs_omt& p) -> bool {
    const overmap_with_local_coords om_loc = get_om_global(p);
    return om_loc.om->check_ot(type, match_type, om_loc.local);
}

auto overmapbuffer::check_overmap_special_type(
    const overmap_special_id& id, const tripoint_abs_omt& loc) -> bool {
    const overmap_with_local_coords om_loc = get_om_global(loc);
    return om_loc.om->check_overmap_special_type(id, om_loc.local);
}

void overmapbuffer::add_unique_special(const overmap_special_id& id) {
    if (contains_unique_special(id)) {
        debugmsg("Unique overmap special placed more than once: %s", id.str());
    }
    (worker_unique_specials != nullptr ? *worker_unique_specials : placed_unique_specials)
        .emplace(id);
}

auto overmapbuffer::contains_unique_special(const overmap_special_id& id) const -> bool {
    return placed_unique_specials.contains(id)
        || (worker_unique_specials != nullptr && worker_unique_specials->contains(id));
}

auto overmapbuffer::is_findable_location(
    const tripoint_abs_omt& location, const omt_find_params& params) -> bool {
    overmap_with_local_coords om_loc;
    if (params.existing_only) {
        om_loc = get_existing_om_global(location);
    } else {
        om_loc = get_om_global(location);
    }

    return is_findable_location(om_loc, params);
}

auto overmapbuffer::is_findable_location(
    const overmap_with_local_coords& om_loc, const omt_find_params& params) -> bool {
    if (om_loc.om == nullptr) { return false; }

    const auto is_seen = om_loc.om->seen(om_loc.local);
    if (params.seen.has_value() && params.seen.value() != is_seen) { return false; }

    const auto is_explored = om_loc.om->explored(om_loc.local);
    if (params.explored.has_value() && params.explored.value() != is_explored) { return false; }

    bool is_excluded = false;
    for (const std::pair<std::string, ot_match_type>& elem : params.exclude_types) {
        is_excluded = om_loc.om->check_ot(elem.first, elem.second, om_loc.local);
        if (is_excluded) { break; }
    }
    if (is_excluded) { return false; }

    bool is_included = false;
    for (const std::pair<std::string, ot_match_type>& elem : params.types) {
        is_included = om_loc.om->check_ot(elem.first, elem.second, om_loc.local);
        if (is_included) { break; }
    }
    if (!is_included) { return false; }

    if (params.om_special) {
        bool meets_om_special =
            om_loc.om->check_overmap_special_type(*params.om_special, om_loc.local);
        if (!meets_om_special) { return false; }
    }

    return true;
}

namespace {
using find_task =
    std::pair<point_abs_om, std::vector<std::pair<tripoint_abs_omt, tripoint_om_omt>>>;

struct find_task_generator {
    const spiral_generator<point> _gen;
    const int _min_z;
    const int _max_z;
    const int _max_coords;
    const int _n_steps;
    spiral_generator<point>::iterator _it;
    const spiral_generator<point>::iterator _end;
    std::pair<point_abs_om, point_om_omt> _current;
    bool _done;

    auto get_om_loc() {
        auto& p = *_it;
        tripoint_abs_omt loc(p.x, p.y, 0);
        point_abs_om om_pos;
        point_om_omt local;
        std::tie(om_pos, local) = project_remain<coords::om>(loc.xy());
        return std::make_pair(om_pos, local);
    }

    find_task_generator(point p, int mind, int maxd, int minz, int maxz, int chunk)
        : _gen(p, mind, maxd),
          _min_z(minz),
          _max_z(maxz),
          _max_coords(chunk),
          _n_steps(chunk / (maxz - minz + 1)),
          _it(_gen.begin()),
          _end(_gen.end()) {
        _current = get_om_loc();
        _done = _end == _it;
    }

    auto operator()() -> std::optional<find_task> {
        if (_done) { return std::nullopt; }

        std::vector<std::pair<tripoint_abs_omt, tripoint_om_omt>> v;
        v.reserve(_max_coords);
        point_abs_om om_loc = _current.first;

        for (int n = 0; n < _n_steps; n++) {
            auto& p = *_it;
            for (int z = _min_z; z <= _max_z; z++) {
                tripoint_abs_omt abs(p.x, p.y, z);
                tripoint_om_omt om(_current.second, z);
                v.emplace_back(abs, om);
            }

            ++_it;
            _current = get_om_loc();
            _done = _end == _it;
            if (_done || _current.first != om_loc) { break; }
        }

        return std::make_pair(om_loc, std::move(v));
    }
};
} // namespace

auto overmapbuffer::find_all(const tripoint_abs_omt& origin, const omt_find_params& params)
    -> std::vector<tripoint_abs_omt> {
    const auto concurrency = std::max(1u, std::thread::hardware_concurrency() - 1);
    // An async search can stop early, and a faster machine would generate more overmaps before it
    // stops.
    if (params.force_sync || concurrency == 1 || replay::active()) {
        return find_all_sync(origin, params);
    } else {
        return find_all_async(origin, params);
    }
}

auto overmapbuffer::find_all_sync(const tripoint_abs_omt& origin, const omt_find_params& params)
    -> std::vector<tripoint_abs_omt> {
    // max_dist == 0 means search a whole overmap diameter.
    const int min_dist = params.search_range.first;
    const int max_dist = params.search_range.second ? params.search_range.second : OMAPX;

    // empty search_layers means origin.z
    const auto search_layers = params.search_layers.value_or(
        std::make_pair(origin.z(), origin.z()));
    const int min_layer = search_layers.first;
    const int max_layer = search_layers.second;

    find_task_generator gen(origin.raw().xy(), min_dist, max_dist, min_layer, max_layer, 256);

    std::vector<tripoint_abs_omt> find_result;
    find_result.reserve(params.max_results.value_or(256));
    while (true) {

        if (params.popup) { params.popup->refresh(); }

        auto task_data = gen();
        if (!task_data.has_value()) { break; }

        auto& [task_om, task_omts] = task_data.value();
        if (params.existing_only && !has(task_om)) { continue; }

        overmap* om_loc = &get(task_om);

        bool done = false;
        for (const auto& loc : task_omts) {
            overmap_with_local_coords q{om_loc, loc.second};
            if (is_findable_location(q, params)) { find_result.push_back(loc.first); }
            if (params.max_results.has_value()
                && find_result.size() == static_cast<size_t>(params.max_results.value())) {
                done = true;
                break;
            }
        }

        if (done) { break; }
    }

    return find_result;
}

auto overmapbuffer::find_all_async(const tripoint_abs_omt& origin, const omt_find_params& params)
    -> std::vector<tripoint_abs_omt> {
    // max_dist == 0 means search a whole overmap diameter.
    const int min_dist = params.search_range.first;
    const int max_dist = params.search_range.second ? params.search_range.second : OMAPX;

    // empty search_layers means origin.z
    const auto search_layers = params.search_layers.value_or(
        std::make_pair(origin.z(), origin.z()));
    const int min_layer = search_layers.first;
    const int max_layer = search_layers.second;
    // const int num_layers = max_layer - min_layer + 1;

    find_task_generator gen(origin.raw().xy(), min_dist, max_dist, min_layer, max_layer, 256);

    std::deque<std::future<std::vector<tripoint_abs_omt>>> tasks;

    std::vector<tripoint_abs_omt> find_result;
    int free_tasks = std::max(1u, std::thread::hardware_concurrency() - 1);
    auto try_finish_task =
        [](std::future<std::vector<tripoint_abs_omt>>& task, std::vector<tripoint_abs_omt>& dst,
           omt_find_params params) -> bool {
        if (task.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            auto task_result = task.get();

            if (!params.max_results.has_value()
                || dst.size() < static_cast<size_t>(params.max_results.value())) {
                std::ranges::copy(task_result, std::back_inserter(dst));
                if (params.max_results.has_value()
                    && dst.size() > static_cast<uint64_t>(params.max_results.value())) {
                    dst.resize(params.max_results.value());
                }
            }

            return true;
        }
        return false;
    };

    while (true) {
        if (params.popup) { params.popup->refresh(); }

        if (!tasks.empty()) {
            if (try_finish_task(tasks.front(), find_result, params)) {
                tasks.pop_front();
                ++free_tasks;
            }
            if (params.max_results.has_value()
                && find_result.size() >= static_cast<uint64_t>(params.max_results.value())) {
                break;
            }
        }

        if (free_tasks == 0) { continue; }

        auto task_data = gen();
        if (!task_data.has_value()) { break; }

        auto& [task_om, task_omts] = task_data.value();

        if (params.existing_only && !has(task_om)) { continue; }

        // auto task_func = [params, this]( point_abs_om l,
        auto task_func =
            [&](point_abs_om l, std::vector<std::pair<tripoint_abs_omt, tripoint_om_omt>> locals) {
                std::vector<tripoint_abs_omt> result;

                overmap* om_loc;
                if (params.existing_only) {
                    om_loc = get_existing(l);
                } else {
                    om_loc = &get(l);
                }
                if (!om_loc) { return result; }

                for (const auto& loc : locals) {
                    overmap_with_local_coords q{om_loc, loc.second};
                    if (is_findable_location(q, params)) { result.push_back(loc.first); }
                    if (params.max_results.has_value()
                        && result.size() == static_cast<uint64_t>(params.max_results.value())) {
                        break;
                    }
                }

                return result;
            };

        auto task = get_thread_pool().submit_returning(task_func, task_om, std::move(task_omts));

        tasks.push_back(std::move(task));

        --free_tasks;
    }

    while (!tasks.empty()) {
        if (params.popup) { params.popup->refresh(); }

        if (try_finish_task(tasks.front(), find_result, params)) {
            tasks.pop_front();
            ++free_tasks;
        }
    }

    return find_result;
}

auto overmapbuffer::find_closest(const tripoint_abs_omt& origin, const omt_find_params& pp)
    -> tripoint_abs_omt {
    // Check the origin before searching adjacent tiles!
    if (pp.search_range.first == 0 && is_findable_location(origin, pp)) { return origin; }

    // By default search overmaps within a radius of 4,
    // i.e. C = current overmap, X = overmaps searched:
    //
    // XXXXXXXXX
    // XXXXXXXXX
    // XXXXXXXXX
    // XXXXXXXXX
    // XXXXCXXXX
    // XXXXXXXXX
    // XXXXXXXXX
    // XXXXXXXXX
    // XXXXXXXXX
    //
    // See overmap::place_specials for how we attempt to insure specials are placed within this
    // range.  The actual number is 5 because 1 covers the current overmap,
    // and each additional one expends the search to the next concentric circle of overmaps.

    omt_find_params params = pp;
    if (params.search_range.second == 0) { params.search_range.second = OMAPX * 5; }
    if (!params.max_results.has_value()) {
        // Limit potential random sample size, scaling with number of terrain types
        params.max_results = 10 * pp.types.size();
    }

    auto scan_result = find_all(origin, params);

    if (scan_result.empty()) { return overmap::invalid_tripoint; }

    std::vector<tripoint_abs_omt> near_points;
    int min_dist = INT_MAX;

    // Only care about the absolute nearest points, so only keep those points
    for (auto& p : scan_result) {
        int dist = square_dist(origin, p);
        if (dist < min_dist) {
            near_points.clear();
            min_dist = dist;
        } else if (dist > min_dist) {
            continue;
        }
        near_points.emplace_back(p);
    }

    // rng is inclusive
    auto random_idx = rng(0, near_points.size() - 1);
    return near_points[random_idx];
}

auto overmapbuffer::find_random(const tripoint_abs_omt& origin, const omt_find_params& params)
    -> tripoint_abs_omt {
    auto found = find_all(origin, params);
    return random_entry(found, overmap::invalid_tripoint);
}

auto overmapbuffer::find_npc(character_id id) -> shared_ptr_fast<npc> {
    for (auto& it : overmaps) {
        if (auto p = it.second->find_npc(id)) { return p; }
    }
    return nullptr;
}

void overmapbuffer::insert_npc(const shared_ptr_fast<npc>& who) {
    assert(who);
    const tripoint_abs_omt npc_omt_pos = who->abs_omt_pos();
    const point_abs_om npc_om_pos = project_to<coords::om>(npc_omt_pos.xy());
    // get() acquires+releases mutex internally (may create the overmap).
    // Lock npc_mutex_ separately afterwards so we never hold both simultaneously,
    // preserving the locking order: mutex → npc_mutex_.
    overmap& om = get(npc_om_pos);
    std::lock_guard<std::mutex> lk(npc_mutex_);
    om.insert_npc(who);
}

auto overmapbuffer::remove_npc(const character_id& id) -> shared_ptr_fast<npc> {
    // Hold a read lock on mutex for safe iteration over overmaps, then
    // npc_mutex_ for the NPC container write.  Order: mutex → npc_mutex_.
    read_lock<std::shared_mutex> rl(mutex);
    std::lock_guard<std::mutex> lk(npc_mutex_);
    for (auto& it : overmaps) {
        if (const auto p = it.second->erase_npc(id)) { return p; }
    }
    debugmsg("overmapbuffer::remove_npc: NPC (%d) not found.", id.get_value());
    return nullptr;
}

auto overmapbuffer::get_npcs_near_player(int radius) -> std::vector<shared_ptr_fast<npc>> {
    tripoint_abs_omt plpos_omt = get_player_character().abs_omt_pos();
    // get_npcs_near needs submap coordinates
    tripoint_abs_sm plpos = project_to<coords::sm>(plpos_omt);
    // INT_MIN is a (a bit ugly) way to inform get_npcs_near not to filter by z-level
    return get_npcs_near(tripoint_abs_sm(plpos.xy(), INT_MIN), radius);
}

auto overmapbuffer::get_overmaps_near(const tripoint_abs_sm& location, const int radius)
    -> std::vector<overmap*> {
    // Grab the corners of a square around the target location at distance radius.
    // Convert to overmap coordinates and iterate from the minimum to the maximum.
    const point_abs_om start = project_to<coords::om>(location.xy() + point(-radius, -radius));
    const point_abs_om end = project_to<coords::om>(location.xy() + point(radius, radius));
    const point_rel_om offset = end - start;

    std::vector<overmap*> result;
    result.reserve((offset.x() + 1) * (offset.y() + 1));

    for (int x = start.x(); x <= end.x(); ++x) {
        for (int y = start.y(); y <= end.y(); ++y) {
            if (overmap* existing_om = get_existing(point_abs_om(x, y))) {
                result.emplace_back(existing_om);
            }
        }
    }

    // Sort the resulting overmaps so that the closest ones are first.
    const tripoint_abs_om center = project_to<coords::om>(location);
    std::ranges::sort(result, [&center](const overmap* lhs, const overmap* rhs) {
        const tripoint_abs_om lhs_pos(lhs->pos(), 0);
        const tripoint_abs_om rhs_pos(rhs->pos(), 0);
        return trig_dist(center, lhs_pos) < trig_dist(center, rhs_pos);
    });

    return result;
}

auto overmapbuffer::get_overmaps_near(const point_abs_sm& p, const int radius)
    -> std::vector<overmap*> {
    return get_overmaps_near(tripoint_abs_sm(p, 0), radius);
}

auto overmapbuffer::get_companion_mission_npcs(int range) -> std::vector<shared_ptr_fast<npc>> {
    std::vector<shared_ptr_fast<npc>> available;
    // TODO: this is an arbitrary radius, replace with something sane.
    for (const auto& npc_ : get_npcs_near_player(range)) {
        if (npc_->has_companion_mission()) { available.push_back(npc_); }
    }
    return available;
}

// If z == INT_MIN, allow all z-levels
auto overmapbuffer::get_npcs_near(const tripoint_abs_sm& p, int radius)
    -> std::vector<shared_ptr_fast<npc>> {
    // get_overmaps_near() acquires+releases mutex internally; collect the list
    // first so we hold npc_mutex_ only while reading NPC containers (not mutex).
    auto nearby = get_overmaps_near(p.xy(), radius);
    std::lock_guard<std::mutex> lk(npc_mutex_);
    std::vector<shared_ptr_fast<npc>> result;
    for (auto& it : nearby) {
        auto temp = it->get_npcs([&](const npc& npc_) {
            // Global position of NPC, in submap coordinates
            // TODO: fix point types
            const tripoint_abs_sm pos(npc_.abs_sm_pos());
            if (p.z() != INT_MIN && pos.z() != p.z()) { return false; }
            return square_dist(p.xy(), pos.xy()) <= radius;
        });
        result.insert(result.end(), temp.begin(), temp.end());
    }
    return result;
}

// If z == INT_MIN, allow all z-levels
auto overmapbuffer::get_npcs_near_omt(const tripoint_abs_omt& p, int radius)
    -> std::vector<shared_ptr_fast<npc>> {
    auto nearby = get_overmaps_near(project_to<coords::sm>(p.xy()), radius);
    std::lock_guard<std::mutex> lk(npc_mutex_);
    std::vector<shared_ptr_fast<npc>> result;
    for (auto& it : nearby) {
        auto temp = it->get_npcs([&](const npc& npc_) {
            // Global position of NPC, in submap coordinates
            tripoint_abs_omt pos = npc_.abs_omt_pos();
            if (p.z() != INT_MIN && pos.z() != p.z()) { return false; }
            return square_dist(p.xy(), pos.xy()) <= radius;
        });
        result.insert(result.end(), temp.begin(), temp.end());
    }
    return result;
}

static auto create_radio_tower_reference(
    const overmap& om, radio_tower& t, const tripoint_abs_sm& center) -> radio_tower_reference {
    // global submap coordinates, same as center is
    const point_abs_sm pos = project_combine(om.pos(), t.pos);
    const int strength = t.strength - rl_dist(tripoint_abs_sm(pos, 0), center);
    return radio_tower_reference{&t, pos, strength};
}

auto overmapbuffer::find_radio_station(const int frequency) -> radio_tower_reference {
    // TODO: fix point types
    const tripoint_abs_sm center(get_player_character().abs_sm_pos());
    for (auto& om : get_overmaps_near(center, RADIO_MAX_STRENGTH)) {
        for (auto& tower : om->radios) {
            const auto rref = create_radio_tower_reference(*om, tower, center);
            if (rref.signal_strength > 0 && tower.frequency == frequency) { return rref; }
        }
    }
    return radio_tower_reference{nullptr, point_abs_sm(), 0};
}

auto overmapbuffer::find_all_radio_stations() -> std::vector<radio_tower_reference> {
    std::vector<radio_tower_reference> result;
    // TODO: fix point types
    const tripoint_abs_sm center(get_player_character().abs_sm_pos());
    // perceived signal strength is distance (in submaps) - signal strength, so towers
    // further than RADIO_MAX_STRENGTH submaps away can never be received at all.
    const int radius = RADIO_MAX_STRENGTH;
    for (auto& om : get_overmaps_near(center, radius)) {
        for (auto& tower : om->radios) {
            const auto rref = create_radio_tower_reference(*om, tower, center);
            if (rref.signal_strength > 0) { result.push_back(rref); }
        }
    }
    return result;
}

auto overmapbuffer::get_overmap_npcs() -> std::vector<shared_ptr_fast<npc>> {
    std::vector<shared_ptr_fast<npc>> result;
    for (auto& om : overmaps) {
        const overmap& overmap = *om.second;
        for (auto& npc_ : overmap.npcs) { result.push_back(npc_); }
    }
    return result;
}

auto overmapbuffer::get_cities_near(const tripoint_abs_sm& location, int radius)
    -> std::vector<city_reference> {
    std::vector<city_reference> result;

    for (const auto om : get_overmaps_near(location, radius)) {
        result.reserve(result.size() + om->cities.size());
        std::ranges::transform(om->cities, std::back_inserter(result), [&](city& element) {
            const auto rel_pos_city = project_to<coords::sm>(element.pos);
            const auto abs_pos_city = tripoint_abs_sm(project_combine(om->pos(), rel_pos_city), 0);
            const auto distance = rl_dist(abs_pos_city, location);

            return city_reference{&element, abs_pos_city, distance};
        });
    }

    std::ranges::sort(result, [](const city_reference& lhs, const city_reference& rhs) {
        return lhs.get_distance_from_bounds() < rhs.get_distance_from_bounds();
    });

    return result;
}

auto overmapbuffer::closest_city(const tripoint_abs_sm& center) -> city_reference {
    constexpr int radius =
        coords::map_squares_per(coords::scale::overmap)
        / coords::map_squares_per(coords::scale::submap);
    const auto cities = get_cities_near(center, radius);

    if (!cities.empty()) { return cities.front(); }

    return city_reference::invalid;
}

auto overmapbuffer::closest_known_city(const tripoint_abs_sm& center) -> city_reference {
    constexpr int radius =
        coords::map_squares_per(coords::scale::overmap)
        / coords::map_squares_per(coords::scale::submap);
    const auto cities = get_cities_near(center, radius);
    const auto it = std::ranges::find_if(cities, [this](const city_reference& elem) {
        const tripoint_abs_omt p = project_to<coords::omt>(elem.abs_sm_pos);
        return seen(p);
    });

    if (it != cities.end()) { return *it; }

    return city_reference::invalid;
}

auto overmapbuffer::get_description_at(const tripoint_abs_sm& where) -> std::string {
    const auto oter = ter(project_to<coords::omt>(where));
    const nc_color ter_color = oter->get_color();
    const std::string ter_name = colorize(oter->get_name(), ter_color);

    if (where.z() != 0) { return ter_name; }

    const auto closest_cref = closest_known_city(where);

    if (!closest_cref) { return ter_name; }

    const auto& closest_city = *closest_cref.city;
    const std::string closest_city_name = colorize(closest_city.name, c_yellow);
    const direction dir = direction_from(closest_cref.abs_sm_pos, where);
    const std::string dir_name = colorize(direction_name(dir), c_light_gray);

    const int sm_size = coords::map_squares_per(coords::scale::submap) * closest_cref.city->size;
    const int sm_dist = closest_cref.distance;

    //~ First parameter is a terrain name, second parameter is a direction, and third parameter is a
    // city name.
    std::string format_string = pgettext("terrain description", "%1$s %2$s from %3$s");
    if (sm_dist <= 3 * sm_size / 4) {
        if (sm_size >= 16) {
            // The city is big enough to be split in districts.
            if (sm_dist <= sm_size / 4) {
                //~ First parameter is a terrain name, second parameter is a direction, and third
                // parameter is a city name.
                format_string = pgettext("terrain description", "%1$s in central %3$s");
            } else {
                //~ First parameter is a terrain name, second parameter is a direction, and third
                // parameter is a city name.
                format_string = pgettext("terrain description", "%1$s in %2$s %3$s");
            }
        } else {
            //~ First parameter is a terrain name, second parameter is a direction, and third
            // parameter is a city name.
            format_string = pgettext("terrain description", "%1$s in %3$s");
        }
    } else if (sm_dist <= sm_size) {
        if (sm_size >= 8) {
            // The city is big enough to have outskirts.
            //~ First parameter is a terrain name, second parameter is a direction, and third
            // parameter is a city name.
            format_string = pgettext("terrain description", "%1$s on the %2$s outskirts of %3$s");
        } else {
            //~ First parameter is a terrain name, second parameter is a direction, and third
            // parameter is a city name.
            format_string = pgettext("terrain description", "%1$s in %3$s");
        }
    }

    return string_format(format_string, ter_name, dir_name, closest_city_name);
}

void overmapbuffer::spawn_monster(const tripoint_abs_sm& p) {
    // Create a copy, so we can reuse x and y later
    point_abs_sm abs_sm = p.xy();
    point_om_sm sm;
    point_abs_om omp;
    std::tie(omp, sm) = project_remain<coords::om>(abs_sm);
    overmap& om = get(omp);
    const tripoint_om_sm current_submap_loc(sm, p.z());
    auto monster_bucket = om.monster_map->equal_range(current_submap_loc);
    std::for_each(
        monster_bucket.first, monster_bucket.second,
        [&](std::pair<const tripoint_om_sm, monster>& monster_entry) {
            monster& this_monster = monster_entry.second;
            const auto ms = this_monster.abs_pos();
            const map& here = get_map();
            const auto local = abs_to_bub(ms);
            if (!here.inbounds(local)) {
                debugmsg(
                    "Monster at bub( %s, %s, %s ), abs( %s, %s, %s ) was out of bounds. Skipping spawn",
                    local.x(), local.y(), local.z(), ms.x(), ms.y(), ms.z());
            }
            monster* const placed =
                g->place_critter_at(make_shared_fast<monster>(this_monster), local);
            if (placed) { placed->on_load(); }
        });
    om.monster_map->erase(current_submap_loc);
}

void overmapbuffer::discard_monster_map(const tripoint_abs_sm& p) {
    auto abs_sm = p.xy();
    point_om_sm sm;
    point_abs_om omp;
    std::tie(omp, sm) = project_remain<coords::om>(abs_sm);
    overmap& om = get(omp);
    const tripoint_om_sm submap_loc(sm, p.z());
    om.monster_map->erase(submap_loc);
}

void overmapbuffer::despawn_monster(const monster& critter) {
    const tripoint_abs_sm abs_sm = project_to<coords::sm>(critter.abs_pos());
    // Get the overmap coordinates and get the overmap, sm is now local to that overmap
    point_abs_om omp;
    tripoint_om_sm sm;
    std::tie(omp, sm) = project_remain<coords::om>(abs_sm);
    overmap& om = get(omp);
    // Store the monster using coordinates local to the overmap.
    if (critter.is_nemesis()) {
        const tripoint_abs_omt abs_omt = project_to<coords::omt>(critter.abs_pos());
        om.place_nemesis(abs_omt);
    } else {
        om.monster_map->insert(std::make_pair(sm, critter));
    }
}

auto overmapbuffer::get_notes(int z, const std::string* pattern) -> overmapbuffer::t_notes_vector {
    t_notes_vector result;
    for (auto& it : overmaps) {
        const overmap& om = *it.second;
        const auto& all_om_notes = om.all_notes(z);
        for (const om_note& note : all_om_notes) {
            if (pattern != nullptr && lcmatch(note.text, *pattern)) { continue; }
            result.emplace_back(project_combine(it.first, note.p), note.text);
        }
    }
    return result;
}

auto overmapbuffer::get_extras(int z, const std::string* pattern)
    -> overmapbuffer::t_extras_vector {
    overmapbuffer::t_extras_vector result;
    for (auto& it : overmaps) {
        const overmap& om = *it.second;
        for (int i = 0; i < OMAPX; i++) {
            for (int j = 0; j < OMAPY; j++) {
                tripoint_om_omt p(i, j, z);
                const string_id<map_extra>& extra = om.extra(p);
                if (extra.is_null()) { continue; }
                const std::string& extra_text = extra.c_str();
                if (pattern != nullptr && lcmatch(extra_text, *pattern)) {
                    // pattern not found in note text
                    continue;
                }
                result.emplace_back(project_combine(om.pos(), p.xy()), om.extra(p));
            }
        }
    }
    return result;
}

auto overmapbuffer::is_safe(const tripoint_abs_omt& p) -> bool {
    for (auto& mongrp : monsters_at(p)) {
        if (!mongrp->is_safe()) { return false; }
    }
    return true;
}

auto overmapbuffer::place_special(
    const overmap_special& special, const tripoint_abs_omt& origin, om_direction::type dir,
    const bool must_be_unexplored, const bool force)
    -> std::optional<std::vector<tripoint_abs_omt>> {
    const overmap_with_local_coords om_loc = get_om_global(origin);

    // Only place this special if we can actually place it per its criteria, or we're forcing
    // the placement, which is mostly a debug behavior, since a forced placement may not function
    // correctly (e.g. won't check correct underlying terrain).
    if (om_loc.om->can_place_special(special, om_loc.local, dir, must_be_unexplored) || force) {
        // Get the closest city that is within the overmap because
        // all of the overmap generation functions only function within
        // the single overmap. If future generation is hoisted up to the
        // buffer to spawn overmaps, then this can also be changed accordingly.
        const city c = om_loc.om->get_nearest_city(om_loc.local);
        std::vector<tripoint_abs_omt> result;
        for (const tripoint_om_omt& p :
             om_loc.om->place_special(special, om_loc.local, dir, c, must_be_unexplored, force)) {
            result.push_back(project_combine(om_loc.om->pos(), p));
        }
        return result;
    }
    return std::nullopt;
}

auto overmapbuffer::place_special(
    const overmap_special_id& special_id, const tripoint_abs_omt& center, int min_radius,
    int max_radius) -> bool {
    // First find the requested special. If it doesn't exist, we're done here.
    if (!special_id.is_valid()) { return false; }
    const overmap_special& special = *special_id;
    const int longest_side = special.longest_side();

    // Get all of the overmaps within the defined radius of the center.
    for (const auto& om :
         get_overmaps_near(project_to<coords::sm>(center),
                           coords::map_squares_per(coords::scale::submap) * max_radius)) {

        // We'll include points that within our radius. We reduce the radius by
        // the length of the longest side of our special so that we don't end up in a
        // scenario where one overmap terrain of the special is within the radius but the
        // rest of it is outside the radius (due to size, rotation, etc), which would
        // then result in us placing the special but then not finding it later if we
        // search using the same radius value we used in placing it.

        std::vector<tripoint_om_omt> points_in_range;
        const int max = std::max(1, max_radius - longest_side);
        const int min = std::min(max, min_radius + longest_side);
        for (const tripoint_abs_omt& p : closest_points_first(center, min, max)) {
            point_abs_om overmap;
            tripoint_om_omt omt_within_overmap;
            std::tie(overmap, omt_within_overmap) = project_remain<coords::om>(p);
            if (overmap == om->pos()) { points_in_range.push_back(omt_within_overmap); }
        }

        // Attempt to place the specials using filtered points. We
        // require they be placed in unexplored terrain right now.
        if (om->place_special_custom(special, points_in_range) > 0) { return true; }
    }

    // If we got this far, we've failed to make the placement.
    return false;
}

auto overmapbuffer::electric_grid_at(const tripoint_abs_omt& p) -> std::set<tripoint_abs_omt> {
    // visited is unordered for O(1) insert/lookup vs O(log n) for std::set.
    std::unordered_set<tripoint_abs_omt> visited;
    std::queue<tripoint_abs_omt> open;
    // Mark visited at enqueue time (not dequeue) to prevent duplicate queue entries.
    visited.emplace(p);
    open.emplace(p);

    // Cache the last overmap pointer to avoid a mutex+hashtable hit on every node.
    // Most grids are contained within a single overmap, so this nearly always hits.
    point_abs_om cached_om_pos = project_remain<coords::om>(p.xy()).quotient;
    overmap* cached_om = &get(cached_om_pos);

    while (!open.empty()) {
        const tripoint_abs_omt elem = open.front();
        open.pop();

        auto [om_pos, local_2d] = project_remain<coords::om>(elem.xy());
        if (om_pos != cached_om_pos) {
            cached_om_pos = om_pos;
            cached_om = &get(om_pos);
        }

        const auto& connections_bitset =
            cached_om->electric_grid_connections[tripoint_om_omt(local_2d, elem.z())];
        for (size_t i = 0; i < six_cardinal_directions.size(); i++) {
            if (connections_bitset.test(i)) {
                tripoint_abs_omt other = elem + six_cardinal_directions[i];
                if (visited.emplace(other).second) { open.emplace(other); }
            }
        }
    }

    return {visited.begin(), visited.end()};
}

auto overmapbuffer::electric_grid_connectivity_at(const tripoint_abs_omt& p)
    -> std::vector<tripoint_rel_omt> {
    std::vector<tripoint_rel_omt> ret;
    ret.reserve(six_cardinal_directions.size());

    overmap_with_local_coords omc = get_om_global(p);
    const auto& connections_bitset = omc.om->electric_grid_connections[omc.local];
    for (size_t i = 0; i < six_cardinal_directions.size(); i++) {
        if (connections_bitset.test(i)) { ret.emplace_back(six_cardinal_directions[i]); }
    }

    return ret;
}

auto overmapbuffer::add_grid_connection(const tripoint_abs_omt& lhs, const tripoint_abs_omt& rhs)
    -> bool {
    if (project_to<coords::om>(lhs).xy() != project_to<coords::om>(rhs).xy()) {
        debugmsg("Connecting grids on different overmaps is not supported yet");
        return false;
    }

    const tripoint_rel_omt coord_diff = rhs - lhs;
    if (std::abs(coord_diff.x()) + std::abs(coord_diff.y()) + std::abs(coord_diff.z()) != 1) {
        debugmsg("Tried to connect non-orthogonally adjacent points");
        return false;
    }

    overmap_with_local_coords lhs_omc = get_om_global(lhs);
    overmap_with_local_coords rhs_omc = get_om_global(rhs);

    const auto lhs_iter = std::ranges::
        find(six_cardinal_directions,

             coord_diff.raw());
    const auto rhs_iter = std::ranges::
        find(six_cardinal_directions,

             -coord_diff.raw());

    size_t lhs_i = std::distance(six_cardinal_directions.begin(), lhs_iter);
    size_t rhs_i = std::distance(six_cardinal_directions.begin(), rhs_iter);

    std::bitset<six_cardinal_directions.size()>& lhs_bitset =
        lhs_omc.om->electric_grid_connections[lhs_omc.local];
    std::bitset<six_cardinal_directions.size()>& rhs_bitset =
        rhs_omc.om->electric_grid_connections[rhs_omc.local];

    if (lhs_bitset[lhs_i] && rhs_bitset[rhs_i]) {
        debugmsg("Tried to connect to grid two points that are connected to each other");
        return false;
    }

    lhs_bitset[lhs_i] = true;
    rhs_bitset[rhs_i] = true;
    distribution_grid_tracker& tracker = get_distribution_grid_tracker();
    tracker.on_changed(project_to<coords::ms>(lhs));
    tracker.on_changed(project_to<coords::ms>(rhs));
    return true;
}

// TODO: Deduplicate with add_grid_connection
auto overmapbuffer::remove_grid_connection(const tripoint_abs_omt& lhs, const tripoint_abs_omt& rhs)
    -> bool {
    const tripoint_rel_omt coord_diff = rhs - lhs;
    if (std::abs(coord_diff.x()) + std::abs(coord_diff.y()) + std::abs(coord_diff.z()) != 1) {
        debugmsg("Tried to disconnect non-orthogonally adjacent points");
        return false;
    }

    overmap_with_local_coords lhs_omc = get_om_global(lhs);
    overmap_with_local_coords rhs_omc = get_om_global(rhs);

    const auto lhs_iter = std::ranges::
        find(six_cardinal_directions,

             coord_diff.raw());
    const auto rhs_iter = std::ranges::
        find(six_cardinal_directions,

             -coord_diff.raw());

    size_t lhs_i = std::distance(six_cardinal_directions.begin(), lhs_iter);
    size_t rhs_i = std::distance(six_cardinal_directions.begin(), rhs_iter);

    std::bitset<six_cardinal_directions.size()>& lhs_bitset =
        lhs_omc.om->electric_grid_connections[lhs_omc.local];
    std::bitset<six_cardinal_directions.size()>& rhs_bitset =
        rhs_omc.om->electric_grid_connections[rhs_omc.local];

    if (!lhs_bitset[lhs_i] && !rhs_bitset[rhs_i]) {
        debugmsg("Tried to disconnect from grid two points with no connection to each other");
        return false;
    }

    lhs_bitset[lhs_i] = false;
    rhs_bitset[rhs_i] = false;
    distribution_grid_tracker& tracker = get_distribution_grid_tracker();
    tracker.on_changed(project_to<coords::ms>(lhs));
    tracker.on_changed(project_to<coords::ms>(rhs));
    return true;
}
