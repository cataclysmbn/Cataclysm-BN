#pragma once

#include "item/location_vector.h"
#include "item/visitable.h"
#include "units/units.h"
#include "utils/ret_val.h"
#include "utils/type_id.h"

#include <cstddef>
#include <functional>
#include <list>
#include <set>
#include <string>
#include <vector>

class Character;
class JsonIn;
class JsonOut;
class item;
struct tripoint;

class item_contents {
public:
    item_contents(item* container);
    /** used to aid migration */
    item_contents(item* container, std::vector<detached_ptr<item>>& items);
    ~item_contents();

    auto empty() const -> bool;
    auto has_processing_items() const -> bool;
    auto processing_items() const -> const std::vector<item*>&;
    auto invalidate_processing_cache() const -> void;

    /** returns a list of pointers to all top-level items */
    auto all_items_top() const -> const std::vector<item*>&;

    /** removes a top-level item */
    auto remove_top(item* it) -> detached_ptr<item>;
    auto remove_top(location_vector<item>::iterator& it, detached_ptr<item>* removed = nullptr)
        -> location_vector<item>::iterator;

    // returns a list of pointers to all items inside recursively
    auto all_items_ptr() -> std::vector<item*>;
    // returns a list of pointers to all items inside recursively
    auto all_items_ptr() const -> std::vector<const item*>;

    /** gets all gunmods in the item */
    auto gunmods() -> std::vector<item*>;
    /** gets all gunmods in the item */
    auto gunmods() const -> std::vector<const item*>;

    /**
     * this is an artifact of the previous code using
     * front() everywhere for contents. this is to aid
     * migration to pockets. please do not use for new functions
     */
    auto front() -> item&;
    auto front() const -> const item&;
    /**
     * this is an artifact of the previous code using
     * back() everywhere for contents. this is to aid
     * migration to pockets. please do not use for new functions
     */
    auto back() -> item&;
    auto back() const -> const item&;

    auto item_size_modifier() const -> units::volume;
    auto item_weight_modifier() const -> units::mass;

    auto best_quality(const quality_id& id) const -> int;

    auto insert_item(detached_ptr<item>&& it) -> ret_val<bool>;

    /**
     * returns the number of items stacks in contents
     * each item that is not count_by_charges,
     * plus whole stacks of items that are
     */
    auto num_item_stacks() const -> size_t;

    auto spill_contents(const tripoint_bub_ms& pos) -> bool;
    auto clear_items() -> std::vector<detached_ptr<item>>;

    /**
     * Sets the items contained to their defaults.
     */
    void set_item_defaults();

    void handle_liquid_or_spill(Character& guy);
    void casings_handle(const std::function<detached_ptr<item>(detached_ptr<item>&&)>& func);

    auto get_item_with(const std::function<bool(const item&)>& filter) -> item*;

    auto has_any_with(const std::function<bool(const item&)>& filter) const -> bool;

    void migrate_item(item& obj, const std::set<itype_id>& migrations);
    auto item_has_uses_recursive() const -> bool;
    auto stacks_with(const item_contents& rhs) const -> bool;
    /**
     * @relates visitable
     * NOTE: upon expansion, this may need to be filtered by type enum depending on accessibility
     */
    auto visit_contents(
        const std::function<VisitResponse(item*, item*)>& func, item* parent = nullptr)
        -> VisitResponse;
    void remove_top_items_with(
        const std::function<detached_ptr<item>(detached_ptr<item>&&)>& filter);

    void remove_items_with(const std::function<VisitResponse(detached_ptr<item>&&)>& filter);

    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);

    void on_destroy();

private:
    auto update_processing_cache() const -> void;

    item* owner;
    location_vector<item> items;
    mutable bool processing_cache_dirty = true;
    mutable std::vector<item*> cached_processing_items;
};
