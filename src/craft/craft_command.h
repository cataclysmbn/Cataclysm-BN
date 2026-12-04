#pragma once

#include "craft/recipe.h"
#include "craft/requirements.h"
#include "math/coordinates.h"
#include "utils/type_id.h"

#include <string>
#include <vector>

class JsonIn;
class JsonOut;
class inventory;
class item;
class Character;
template <typename T> struct enum_traits;

/**
 *   enum used by comp_selection to indicate where a component should be consumed from.
 */
enum class usage_from : int {
    none = 0,
    map = 1,
    player = 2,
    both = 1 | 2,
    cancel = 4, // FIXME: hacky.
    num_usages_from
};

template <> struct enum_traits<usage_from> {
    static constexpr usage_from last = usage_from::num_usages_from;
};

inline auto operator&(usage_from l, usage_from r) -> bool {
    using I = std::underlying_type_t<usage_from>;
    return static_cast<I>(l) & static_cast<I>(r);
}

/**
 *   Struct that represents a selection of a component for crafting.
 */
template <typename CompType> struct comp_selection {
    comp_selection() = default;
    comp_selection(usage_from use_from, const CompType& comp = CompType())
        : use_from(use_from),
          comp(comp) {}
    comp_selection(const comp_selection&) = default;
    auto operator=(const comp_selection&) -> comp_selection& = default;
    /** Tells us where the selected component should be used from. */
    usage_from use_from = usage_from::none;
    CompType comp;

    /** provides a translated name for 'comp', suffixed with it's location e.g '(nearby)'. */
    auto nname() const -> std::string;

    void serialize(JsonOut& jsout) const;
    void deserialize(JsonIn& jsin);

    auto operator==(const comp_selection& other) const -> bool {
        return use_from == other.use_from && comp == other.comp;
    }
};

/**
 *   Class that describes a crafting job.
 *
 *   The class has functions to execute the crafting job.
 */
class craft_command {
public:
    /** Instantiates an empty craft_command, which can't be executed. */
    craft_command() = default;
    craft_command(
        const recipe* to_make, int batch_size, bool is_long, Character* crafter,
        const tripoint_bub_ms& loc = tripoint_bub_ms::zero())
        : rec(to_make),
          batch_size(batch_size),
          longcraft(is_long),
          crafter(crafter),
          loc(loc) {}

    /** Selects components to use for the craft, then assigns the crafting activity to 'crafter'. */
    void execute(const tripoint_bub_ms& new_loc = tripoint_bub_ms::zero());

    /**
     * Consumes the selected components and returns the resulting in progress craft item.
     * Must be called after execute().
     */
    auto create_in_progress_craft() -> detached_ptr<item>;

    auto is_long() const -> bool { return longcraft; }

    auto has_cached_selections() const -> bool {
        return !item_selections.empty() || !tool_selections.empty();
    }

    auto empty() const -> bool { return rec == nullptr; }
    auto get_skill_id() -> skill_id;

    auto get_batch_size() const -> int { return batch_size; }
    auto get_crafter() const -> Character* { return crafter; }
    auto set_crafter(Character* c) -> void { crafter = c; }
    auto get_item_selections() const -> const std::vector<comp_selection<item_comp>>& {
        return item_selections;
    }
    auto get_tool_selections() const -> const std::vector<comp_selection<tool_comp>>& {
        return tool_selections;
    }

private:
    const recipe* rec = nullptr;
    int batch_size = 0;
    /**
     * Indicates whether the player has initiated a one off craft or wishes to craft as
     * long as possible.
     */
    bool longcraft = false;
    // This is mainly here for maintainability reasons.
    Character* crafter = nullptr;

    recipe_filter_flags flags = recipe_filter_flags::none;

    // Location of the workbench to place the item on
    // zero_tripoint indicates crafting without a workbench
    tripoint_bub_ms loc = tripoint_bub_ms::zero();

    std::vector<comp_selection<item_comp>> item_selections;
    std::vector<comp_selection<tool_comp>> tool_selections;

    /** Checks if tools we selected in a previous call to execute() are still available. */
    auto check_item_components_missing(const inventory& map_inv) const
        -> std::vector<comp_selection<item_comp>>;
    /** Checks if items we selected in a previous call to execute() are still available. */
    auto check_tool_components_missing(const inventory& map_inv) const
        -> std::vector<comp_selection<tool_comp>>;

    /** Creates a continue pop up asking to continue crafting and listing the missing components */
    auto query_continue(
        const std::vector<comp_selection<item_comp>>& missing_items,
        const std::vector<comp_selection<tool_comp>>& missing_tools) -> bool;
};
