#include "item/item_contents.h"

#include "character/character.h"
#include "item/handle_liquid.h"
#include "item/item.h"
#include "item/itype.h"
#include "item/locations.h"
#include "map/map.h"
#include "utils/enums.h"

#include <algorithm>
#include <limits>
#include <memory>

struct tripoint;

item_contents::item_contents(item* container)
    : owner(container),
      items(new contents_item_location(container)) {}
/** used to aid migration */
item_contents::item_contents(item* container, std::vector<detached_ptr<item>>& items)
    : owner(container),
      items(new contents_item_location(container), items) {}

item_contents::~item_contents() = default;

auto item_contents::empty() const -> bool { return items.empty(); }

auto item_contents::has_processing_items() const -> bool {
    update_processing_cache();
    return !cached_processing_items.empty();
}

auto item_contents::processing_items() const -> const std::vector<item*>& {
    update_processing_cache();
    return cached_processing_items;
}

auto item_contents::invalidate_processing_cache() const -> void { processing_cache_dirty = true; }

auto item_contents::update_processing_cache() const -> void {
    if (!processing_cache_dirty) { return; }

    cached_processing_items.clear();
    for (item* const& contained_item : items) {
        if (contained_item->needs_processing()) {
            cached_processing_items.push_back(contained_item);
        }
    }
    processing_cache_dirty = false;
}

auto item_contents::insert_item(detached_ptr<item>&& it) -> ret_val<bool> {
    bool stacked = false;
    if (it->count_by_charges()) {
        for (item* check : items) {
            // NOLINTNEXTLINE(bugprone-use-after-move)
            if (check->merge_charges(std::move(it))) {
                stacked = true;
                break;
            }
        }
    }

    if (!stacked) {
        // NOLINTNEXTLINE(bugprone-use-after-move)
        items.push_back(std::move(it));
    }

    if (owner != nullptr) {
        owner->invalidate_processing_cache_upwards();
    } else {
        invalidate_processing_cache();
    }
    return ret_val<bool>::make_success();
}

auto item_contents::num_item_stacks() const -> size_t { return items.size(); }

auto item_contents::spill_contents(const tripoint_bub_ms& pos) -> bool {
    for (detached_ptr<item>& it : clear_items()) {
        get_map().add_item_or_charges(pos, std::move(it));
    }
    return true;
}

void item_contents::handle_liquid_or_spill(Character& guy) {
    const bool had_items = !items.empty();
    for (auto iter = items.begin(); iter != items.end();) {
        if ((*iter)->made_of(LIQUID)) {
            detached_ptr<item> det;
            iter = items.erase(iter, &det);
            liquid_handler::handle_all_liquid(std::move(det), 1);
        } else {
            detached_ptr<item> det;
            iter = items.erase(iter, &det);
            guy.i_add_or_drop(std::move(det));
        }
    }
    if (had_items) {
        if (owner != nullptr) {
            owner->invalidate_processing_cache_upwards();
        } else {
            invalidate_processing_cache();
        }
    }
}

void item_contents::casings_handle(
    const std::function<detached_ptr<item>(detached_ptr<item>&&)>& func) {
    static const flag_id json_flag_CASING("CASING");
    auto changed = false;
    items.remove_with([&func, &changed](detached_ptr<item>&& it) {
        if (it->has_flag(json_flag_CASING)) {
            changed = true;
            it->unset_flag(json_flag_CASING);
            it = func(std::move(it));
            if (it) { it->set_flag(json_flag_CASING); }
        }
        return std::move(it);
    });
    if (changed) {
        if (owner != nullptr) {
            owner->invalidate_processing_cache_upwards();
        } else {
            invalidate_processing_cache();
        }
    }
}

auto item_contents::clear_items() -> std::vector<detached_ptr<item>> {
    auto ret = items.clear();
    if (owner != nullptr) {
        owner->invalidate_processing_cache_upwards();
    } else {
        invalidate_processing_cache();
    }
    return ret;
}

void item_contents::on_destroy() { items.on_destroy(); }

void item_contents::set_item_defaults() {
    /* For Items with a magazine or battery in its contents */
    for (item* const& contained_item : items) {
        /* for guns and other items defined to have a magazine but don't use "ammo" */
        if (contained_item->is_magazine()) {
            contained_item
                ->ammo_set(contained_item->ammo_default(), contained_item->ammo_capacity() / 2);
        } else { // Contents are batteries or food
            contained_item->charges = contained_item->typeId()->charges_default();
        }
    }
}

void item_contents::migrate_item(item& obj, const std::set<itype_id>& migrations) {
    for (const itype_id& c : migrations) {
        if (std::ranges::none_of(items, [&](const item* const& e) { return e->typeId() == c; })) {
            obj.put_in(item::spawn(c, obj.birthday()));
        }
    }
}

auto item_contents::has_any_with(const std::function<bool(const item& it)>& filter) const -> bool {
    return std::ranges::any_of(items, [&filter](const item* const& it) -> bool {
        return filter(*it);
    });
}

auto item_contents::stacks_with(const item_contents& rhs) const -> bool {
    return std::equal(
        items.begin(), items.end(), rhs.items.begin(),
        [](const item* const& a, const item* const& b) {
            return a->charges == b->charges && a->stacks_with(*b);
        });
}

auto item_contents::get_item_with(const std::function<bool(const item& it)>& filter) -> item* {
    auto bomb_it = std::ranges::find_if(items, [&filter](const item* const& it) -> bool {
        return filter(*it);
    });
    if (bomb_it == items.end()) {
        return nullptr;
    } else {
        return *bomb_it;
    }
}

auto item_contents::all_items_top() const -> const std::vector<item*>& { return items.as_vector(); }

auto item_contents::remove_top(item* it) -> detached_ptr<item> {
    auto iter = std::ranges::find_if(items, [&it](item*& against) { return against == it; });
    detached_ptr<item> ret;
    items.erase(iter, &ret);
    if (owner != nullptr) {
        owner->invalidate_processing_cache_upwards();
    } else {
        invalidate_processing_cache();
    }
    return ret;
}

auto item_contents::remove_top(location_vector<item>::iterator& it, detached_ptr<item>* removed)
    -> location_vector<item>::iterator {
    const auto ret = items.erase(it, removed);
    if (owner != nullptr) {
        owner->invalidate_processing_cache_upwards();
    } else {
        invalidate_processing_cache();
    }
    return ret;
}

auto item_contents::all_items_ptr() -> std::vector<item*> {
    std::vector<item*> ret;
    for (item* const& it : items) {
        ret.push_back(it);
        std::vector<item*> inside = it->contents.all_items_ptr();
        // TODO!:check
        ret.insert(ret.end(), inside.begin(), inside.end());
    }
    return ret;
}

auto item_contents::all_items_ptr() const -> std::vector<const item*> {
    std::vector<const item*> ret;
    for (const item* const& it : items) {
        ret.push_back(it);
        std::vector<const item*> inside = it->contents.all_items_ptr();
        ret.insert(ret.end(), inside.begin(), inside.end());
    }
    return ret;
}

auto item_contents::gunmods() -> std::vector<item*> {
    std::vector<item*> res;
    for (item*& e : items) {
        if (e->is_gunmod()) { res.push_back(e); }
    }
    return res;
}

auto item_contents::gunmods() const -> std::vector<const item*> {
    std::vector<const item*> res;
    for (const item* const& e : items) {
        if (e->is_gunmod()) { res.push_back(e); }
    }
    return res;
}

auto item_contents::front() -> item& { return *items.front(); }

auto item_contents::front() const -> const item& { return *items.front(); }

auto item_contents::back() -> item& { return *items.back(); }

auto item_contents::back() const -> const item& { return *items.back(); }

auto item_contents::item_size_modifier() const -> units::volume {
    units::volume ret = 0_ml;
    for (const item* const& it : items) { ret += it->volume(); }
    return ret;
}

auto item_contents::item_weight_modifier() const -> units::mass {
    units::mass ret = 0_gram;
    for (const item* const& it : items) { ret += it->weight(); }
    return ret;
}

auto item_contents::best_quality(const quality_id& id) const -> int {
    int ret = INT_MIN;
    for (const item* const& it : items) { ret = std::max(ret, it->get_quality(id)); }
    return ret;
}

void item_contents::remove_top_items_with(
    const std::function<detached_ptr<item>(detached_ptr<item>&&)>& filter) {
    remove_items_with([&filter](detached_ptr<item>&& e) {
        e = filter(std::move(e));
        return VisitResponse::SKIP;
    });
}
