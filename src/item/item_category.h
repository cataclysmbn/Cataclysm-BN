#pragma once

#include "utils/flat_set.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <optional>
#include <string>
#include <vector>

class JsonIn;
class JsonObject;
class item;

// this is a helper struct with rules for picking a zone
struct zone_priority_data {
    bool was_loaded = false;
    zone_type_id id;
    cata::flat_set<flag_id> flags;

    void deserialize(JsonIn& jsin);
    void load(JsonObject& jo);
};
/**
 * Contains metadata for one category of items
 *
 * Every item belongs to a category (e.g. weapons, armor, food, etc).  This class
 * contains the info about one such category.  Actual categories are normally added
 * by class @ref Item_factory from definitions in the JSON data files.
 */
class item_category {
private:
    /** Name of category for displaying to the user */
    translation name_;
    /** Used to sort categories when displaying.  Lower values are shown first. */
    int sort_rank_ = 0;

    std::optional<zone_type_id> zone_;
    std::vector<zone_priority_data> zone_priority_;

public:
    /** Unique ID of this category, used when loading from JSON. */
    item_category_id id;

    item_category() = default;
    /**
     * @param id @ref id_
     * @param name @ref name_
     * @param sort_rank @ref sort_rank_
     */
    item_category(const item_category_id& id, const translation& name, int sort_rank)
        : name_(name),
          sort_rank_(sort_rank),
          id(id) {}
    item_category(const std::string& id, const translation& name, int sort_rank)
        : name_(name),
          sort_rank_(sort_rank),
          id(item_category_id(id)) {}

    auto name() const -> std::string;
    auto get_id() const -> item_category_id;
    auto priority_zone(const item& it) const -> std::optional<zone_type_id>;
    auto zone() const -> std::optional<zone_type_id>;
    auto sort_rank() const -> int;

    /**
     * Comparison operators
     *
     * Used for sorting.  Will result in sorting by @ref sort_rank, then by @ref name, then by @ref
     * id.
     */
    /*@{*/
    auto operator<(const item_category& rhs) const -> bool;
    auto operator==(const item_category& rhs) const -> bool;
    auto operator!=(const item_category& rhs) const -> bool;
    /*@}*/

    // generic_factory stuff
    bool was_loaded = false;

    static void load_item_cat(const JsonObject& jo, const std::string& src);
    void load(const JsonObject& jo, const std::string&);
};
