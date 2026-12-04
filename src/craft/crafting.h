#pragma once

#include "activity/activity_speed_adapters.h"
#include "math/point.h"
#include "utils/ret_val.h"
#include "utils/type_id.h"

#include <list>
#include <optional>
#include <set>
#include <vector>

class avatar;
class Character;
class inventory;
class item;
class recipe;
struct iuse_location;
struct tool_comp;

enum class cost_adjustment : int;

struct bench_location {
    explicit bench_location(bench_type type, tripoint_abs_ms position)
        : type(type),
          position(position) {}
    bench_type type;
    tripoint_abs_ms position;
};
template <typename Type> struct comp_selection;

/**
 * @brief Removes any (removable) ammo and stores it in character's inventory.
 */
void remove_ammo(item& dis_item, Character& who);
/**
 * @brief Removes any (removable) ammo from each item and stores it in character's inventory.
 */
void remove_ammo(std::vector<item*>& dis_items, Character& who);

auto find_best_bench(const Character& who, const item& craft) -> bench_location;

auto workbench_crafting_speed_multiplier(const item& craft, const bench_location& bench) -> float;
auto morale_crafting_speed_multiplier(const Character& who, const recipe& rec) -> float;
auto lighting_crafting_speed_multiplier(const Character& who, const recipe& rec) -> float;
auto crafting_speed_multiplier(const Character& who, const recipe& rec, bool) -> float;
auto crafting_speed_multiplier(
    const Character& who, const item& craft, const bench_location& bench,
    std::optional<float> tools_multi_override = std::nullopt) -> float;
auto highest_component_relative_rot(const std::vector<item*>& components) -> double;
void complete_craft(Character& who, item& craft);

void set_components(
    item& of, const std::vector<item*>& used, const int batch_size, const size_t offset);

namespace crafting {
auto best_bench_here(const item& craft, const tripoint_bub_ms& loc, bool can_lift)
    -> std::pair<bench_type, float>;
/**
 * Returns the set of book types in crafting_inv that provide the
 * given recipe.
 * @param c Character whose skills are used to limit the available recipes
 * @param crafting_inv Current available items that may contain readable books
 * @param r Recipe to search for in the available books
 */
auto get_books_for_recipe(const Character& c, const inventory& crafting_inv, const recipe* r)
    -> std::set<itype_id>;

/**
 * Returns the set of book types that provide the given recipe.
 */
auto get_books_for_recipe(const recipe* r) -> std::set<itype_id>;

auto charges_for_complete(int full_charges) -> int;
auto charges_for_starting(int full_charges) -> int;
auto charges_for_continuing(int full_charges) -> int;

/**
 * Returns selected tool component that matches one of the expected ones.
 * @param tools tools to match
 * @param batch size of batch to craft, multiplier on expected charges
 * @param map_inv map inventory to select from
 * @param player_with_inv if not null, character who provides additional inventory
 * @param hotkeys hotkeys available to the menu
 * @param can_cancel can the selection be aborted with no result
 * @param adjustment affects required charges, see @ref cost_adjustment
 */
auto select_tool_component(
    const std::vector<tool_comp>& tools, int batch, const inventory& map_inv,
    Character* player_with_inv, bool can_cancel, const std::string& hotkeys,
    cost_adjustment adjustment) -> comp_selection<tool_comp>;

auto select_tool_component(
    const std::vector<tool_comp>& tools, int batch, const inventory& map_inv,
    Character* player_with_inv, bool can_cancel = false) -> comp_selection<tool_comp>;

/** Check if character can disassemble an item using the given crafting inventory. */
auto can_disassemble(const Character& who, const item& obj, const inventory& inv) -> ret_val<bool>;

/**
 * Prompt for an item to disassemble, then start activity.
 */
auto disassemble(avatar& you) -> bool;

/**
 * Prompt to disassemble given item, then start activity.
 */
auto disassemble(avatar& you, item& target) -> bool;

/**
 * Start an activity to disassemble all items in avatar's square.
 */
auto disassemble_all(avatar& you, bool recursively) -> bool;

/**
 * Complete disassembly of target item.
 */
void complete_disassemble(Character& who, const iuse_location& target, const tripoint_bub_ms& pos);

} // namespace crafting
