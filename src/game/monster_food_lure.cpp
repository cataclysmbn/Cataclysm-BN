#include "game/monster_food_lure.h"

#include "avatar.h"
#include "game.h"
#include "item.h"
#include "itype.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/submap.h"
#include "math/line.h"
#include "messages.h"
#include "monster.h"
#include "mtype.h"
#include "translations.h"

#include <algorithm>
#include <array>
#include <functional>
#include <ranges>
#include <string>

namespace food_lure {

auto is_domestic(const mtype& type) -> bool { return !type.petfood.food.empty(); }

auto matches_pet_food(const mtype& type, const item& food) -> bool {
    namespace ranges = std::ranges;
    if (!food.is_comestible()) { return false; }
    const auto& item_tags = food.get_comestible()->petfood;
    const auto has_tag = [&](const auto& tag) { return item_tags.contains(tag); };
    return ranges::any_of(type.petfood.food, has_tag);
}

auto matches_diet(const mtype& type, const item& food) -> bool {
    return !type.diet.empty() && food.is_comestible() && food.made_of_any(type.diet);
}

auto seeks_food(const monster& mon) -> bool {
    return mon.friendly == 0 && !mon.is_hallucination()
        && (is_domestic(*mon.type) || !mon.type->diet.empty());
}

namespace {

const auto effect_mon_feeding = efftype_id("mon_feeding");
const auto effect_well_fed = efftype_id("well_fed");

/// Z-levels on which a monster looks for food.
struct level_span {
    int lowest;
    int highest;
};

/// A flier in the sky above ground also looks down through open air, so it can land on food.
/// Underground levels cannot be seen from the sky, so the search stops at ground level.
auto lure_levels(const monster& mon) -> level_span {
    const auto z = mon.bub_pos().z();
    if (!mon.flies() || z <= 0) { return {.lowest = z, .highest = z}; }
    return {.lowest = std::max(0, z - lure_radius), .highest = z};
}

auto in_lure_reach(const monster& mon, const tripoint_bub_ms& p) -> bool {
    const auto levels = lure_levels(mon);
    const auto pos = mon.bub_pos();
    return p.z() >= levels.lowest && p.z() <= levels.highest
        && rl_dist(pos.xy(), p.xy()) <= lure_radius;
}

const auto flag_CONTAINER = std::string("CONTAINER");

/// Returns the food tile on `p` with the comestibles among `items`. Returns nothing when no
/// monster can stand on `p` or when the food lies in a sealed container.
auto food_tile(map& here, const tripoint_bub_ms& p, const auto& items) -> std::optional<lure_tile> {
    auto foods = std::vector<const item*>{};
    for (const item* it : items) {
        if (it->is_comestible()) { foods.push_back(it); }
    }
    if (foods.empty() || here.impassable(p)) { return std::nullopt; }
    const auto enclosed = here.has_flag_ter_or_furn(flag_CONTAINER, p);
    if (enclosed && here.has_flag_ter_or_furn(TFLAG_SEALED, p)) { return std::nullopt; }
    return lure_tile{.pos = p, .enclosed = enclosed, .foods = std::move(foods)};
}

/// Adds the food tiles of one submap. Reads the item lists of the submap directly, to skip the map
/// lookup for tiles without items.
auto append_submap(map& here, const tripoint_bub_sm& sm, lure_snapshot& tiles) -> void {
    const auto origin = project_to<coords::ms>(sm);
    auto local = point_sm_ms{};
    const auto view = here.get_submap_view_at(origin, local);
    if (!view) { return; }
    const auto& grid = view->get_submap();
    for (const auto& l : view->tiles()) {
        const auto& items = grid.get_items(l);
        if (items.empty()) { continue; }
        if (auto tile = food_tile(here, origin + tripoint_rel_ms(l.x(), l.y(), 0), items)) {
            tiles.push_back(std::move(*tile));
        }
    }
}

/// Adds the submaps of the search area of `mon`.
auto append_search_submaps(
    const map& here, const monster& mon, std::vector<tripoint_bub_sm>& submaps) -> void {
    const auto levels = lure_levels(mon);
    const auto pos = mon.bub_pos();
    const auto last = here.getmapsize() * SEEX - 1;
    const auto sm_x = [&](int x) { return std::clamp(x, 0, last) / SEEX; };
    const auto sm_y = [&](int y) { return std::clamp(y, 0, last) / SEEY; };
    for (auto z = levels.lowest; z <= levels.highest; ++z) {
        for (auto x = sm_x(pos.x() - lure_radius); x <= sm_x(pos.x() + lure_radius); ++x) {
            for (auto y = sm_y(pos.y() - lure_radius); y <= sm_y(pos.y() + lure_radius); ++y) {
                submaps.emplace_back(x, y, z);
            }
        }
    }
}

/// Whether a search can give the monster a food goal at all.
auto is_hungry_seeker(const monster& mon) -> bool {
    return seeks_food(mon) && !mon.has_effect(effect_well_fed);
}

/// Collects the food tiles for the hungry seekers in `critters`. For a seeker that needs a full
/// search, reads the submaps around it. For other seekers, reads only the tile under the seeker and
/// its goal, `goal_of(mon)`. Reads each submap once, also when many seekers search it.
auto collect(map& here, const auto& critters, const auto& goal_of) -> lure_snapshot {
    namespace ranges = std::ranges;
    const auto valid = [](const monster* c) {
        return c != nullptr && !c->is_dead() && is_hungry_seeker(*c);
    };
    auto seekers = critters | std::views::filter(valid);

    auto points = std::vector<tripoint_bub_ms>{};
    for (auto* mon : seekers) {
        if (!is_search_turn(*mon)) {
            points.push_back(mon->bub_pos());
            points.push_back(goal_of(*mon));
        }
    }
    ranges::sort(points, std::less<>{});
    const auto [first, last] = ranges::unique(points);
    points.erase(first, last);
    auto tiles = lure_snapshot{};
    for (const auto& p : points) {
        if (!here.has_items(p)) { continue; }
        if (auto tile = food_tile(here, p, here.i_at(p))) { tiles.push_back(std::move(*tile)); }
    }

    auto submaps = std::vector<tripoint_bub_sm>{};
    for (auto* mon : seekers) {
        if (needs_full_search(*mon, tiles, goal_of(*mon))) {
            append_search_submaps(here, *mon, submaps);
        }
    }
    ranges::sort(submaps, std::less<>{});
    const auto [sm_first, sm_last] = ranges::unique(submaps);
    submaps.erase(sm_first, sm_last);
    // Drop the tiles that the submap scan below adds again.
    std::erase_if(tiles, [&](const lure_tile& t) {
        return ranges::binary_search(submaps, project_to<coords::sm>(t.pos), std::less<>{});
    });
    for (const auto& sm : submaps) { append_submap(here, sm, tiles); }
    // Monsters check on worker threads whether they see the food, and a read there does not build
    // a deferred lightmap.
    for (const auto& tile : tiles) { here.ensure_lightmap(tile.pos.z()); }
    return tiles;
}

auto find_wanted_food_at(const monster& mon, const tripoint_bub_ms& pos) -> item* {
    auto& here = get_map();
    if (!here.has_items(pos)) { return nullptr; }
    for (item* it : here.i_at(pos)) {
        if (it->is_comestible() && wants_food(mon, *it)) { return it; }
    }
    return nullptr;
}

/// Consumes one unit of exactly the chosen item, not of another stack of the same type.
auto eat_one(const tripoint_bub_ms& pos, item& food) -> void {
    if (food.count_by_charges() && food.charges > 1) {
        food.mod_charges(-1);
    } else {
        get_map().i_rem(pos, &food);
    }
}

} // namespace

auto collect_lure_tiles(map& here, std::span<monster* const> critters) -> lure_snapshot {
    return collect(here, critters, [](monster& mon) { return mon.move_target(); });
}

auto collect_lure_tiles_near(map& here, const monster& mon, const tripoint_bub_ms& goal)
    -> lure_snapshot {
    const auto critters = std::array{&mon};
    return collect(here, critters, [&](const monster& /*mon*/) { return goal; });
}

auto is_search_turn(const monster& mon) -> bool {
    // Monsters have no persistent id, and their addresses differ between runs. Take the number the
    // creature tracker gave the monster to spread them over the period. The number stays when the
    // monster moves.
    const auto offset = mon.spawn_order % search_period;
    return (to_turn<int>(calendar::turn) + offset) % search_period == 0;
}

auto needs_full_search(
    const monster& mon, std::span<const lure_tile> tiles, const tripoint_bub_ms& goal) -> bool {
    namespace ranges = std::ranges;
    if (is_search_turn(mon)) { return true; }
    if (!mon.heading_to_food) { return false; }
    const auto at_goal = ranges::find(tiles, goal, &lure_tile::pos);
    const auto wanted = [&](const item* f) { return wants_food(mon, *f); };
    return at_goal == tiles.end() || ranges::none_of(at_goal->foods, wanted);
}

auto wants_food(const monster& mon, const item& food) -> bool {
    return matches_pet_food(*mon.type, food) || matches_diet(*mon.type, food);
}

auto pick_lure_goal(const lure_goal_query& query) -> std::optional<tripoint_bub_ms> {
    using namespace std::views;
    namespace ranges = std::ranges;
    const auto& mon = query.mon;
    const auto pos = mon.bub_pos();

    auto food_tiles = std::vector<tripoint_bub_ms>{};
    if (!mon.has_effect(effect_well_fed)) {
        const auto in_reach = [&](const lure_tile& t) {
            // Food inside an open container shows only from next to it, as it does for the player.
            return (query.full_search || t.pos == pos || t.pos == query.current_goal)
                && (!t.enclosed || rl_dist(pos, t.pos) <= 1) && in_lure_reach(mon, t.pos);
        };
        const auto has_wanted = [&](const lure_tile& t) {
            const auto wanted = [&](const item* f) { return wants_food(mon, *f); };
            return ranges::any_of(t.foods, wanted);
        };
        food_tiles =
            query.tiles | filter(in_reach) | filter(has_wanted) | transform(&lure_tile::pos)
            | ranges::to<std::vector>();
        // Keep the order of tiles at one distance: std::sort orders them differently with each
        // standard library.
        ranges::stable_sort(food_tiles, {}, [&](const auto& p) { return rl_dist(pos, p); });
    }

    if (!food_tiles.empty() && food_tiles.front() == pos) { return pos; }
    if (food_tiles.empty()) { return std::nullopt; }
    if (!query.full_search) {
        // Only the remembered goal is left, which the monster saw on its search turn.
        return food_tiles.front();
    }
    // Food behind walls must not cost a line of sight check per tile.
    const auto nearest = food_tiles | take(max_sight_checks);
    const auto seen = [&](const tripoint_bub_ms& p) { return mon.sees(p); };
    const auto visible = ranges::find_if(nearest, seen);
    if (visible == nearest.end()) { return std::nullopt; }
    return *visible;
}

auto process_feeding(monster& mon) -> bool {
    if (!seeks_food(mon)) { return false; }
    const auto feeding = mon.has_effect(effect_mon_feeding);
    if (!feeding && (mon.has_effect(effect_well_fed) || !mon.is_wandering())) { return false; }
    auto* food = find_wanted_food_at(mon, mon.bub_pos());
    if (feeding) {
        // Fleeing, chasing or being led away leaves the meal unfinished.
        if (food == nullptr || !mon.is_wandering()) {
            mon.remove_effect(effect_mon_feeding);
            return false;
        }
        const auto started = mon.get_effect(effect_mon_feeding).get_start_time();
        if (calendar::turn - started < feeding_time) { return true; }
        if (g->u.sees(mon)) {
            add_msg(_("The %1$s finishes eating the %2$s."), mon.name(), food->tname());
        }
        eat_one(mon.bub_pos(), *food);
        mon.remove_effect(effect_mon_feeding);
        mon.add_effect(effect_well_fed, well_fed_duration);
        return true;
    }
    if (food == nullptr) { return false; }
    if (g->u.sees(mon)) {
        add_msg(_("The %1$s starts eating the %2$s."), mon.name(), food->tname());
    }
    // Margin so that the effect cannot run out before the meal completes.
    mon.add_effect(effect_mon_feeding, feeding_time + 1_minutes);
    return true;
}

} // namespace food_lure
