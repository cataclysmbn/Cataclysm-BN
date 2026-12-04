#pragma once

#include "item/item_handling_util.h"
#include "item/pickup_token.h"
#include "math/coordinates.h"

#include <functional>
#include <list>
#include <optional>
#include <string>
#include <utility>

struct tripoint;

class avatar;
class item;
class player;
class repair_item_actor;
class Character;

using item_filter = std::function<bool(const item&)>;

namespace game_menus {

namespace inv {
// item selector for all items in @you's inventory.
auto titled_menu(avatar& you, const std::string& title, const std::string& none_message = "")
    -> item*;
// item selector for items in @you's inventory with a filter
auto titled_filter_menu(
    const item_filter& filter, avatar& you, const std::string& title,
    const std::string& none_message = "", int radius = -1) -> item*;

/**
 * @name Customized inventory menus
 *
 * The functions here execute customized inventory menus for specific game situations.
 * Each menu displays only related inventory (or nearby) items along with context dependent
 * information. More functions will follow. TODO: update all 'inv_for...()' functions to return @ref
 * item_location instead of plain int and move them here.
 * @return Either location of the selected item or null location if none was selected.
 */
/*@{*/

void common(avatar& you);
void compare(player& p, const std::optional<tripoint_rel_ms>& offset);
void compare(const item& left, const item& right);
/** Assign (or reassign from existing) letter to item in character's inventory. */
void reassign_letter(Character& who, item& it, int invlet);
/** Prompt to assign (or clear) letter to item in character's inventory. */
void prompt_reassign_letter(Character& who, item& it);
void swap_letters(player& p);

/**
 * Select items to drop.
 * @return A list of pairs of item_location, quantity.
 */
auto multidrop(player& p) -> drop_locations;
auto pickup_from_tile(player& p, const tripoint_bub_ms& target)
    -> std::vector<pickup::pick_drop_selection>;
auto pickup_nearby(player& p) -> std::vector<pickup::pick_drop_selection>;

/** Consuming an item. */
auto consume(player& p) -> item*;
/** Consuming a food item via a custom menu. */
auto consume_food(player& p) -> item*;
/** Consuming a drink item via a custom menu. */
auto consume_drink(player& p) -> item*;
/** Consuming a medication item via a custom menu. */
auto consume_meds(player& p) -> item*;
/** Choosing a container for liquid. */
auto container_for(avatar& you, const item& liquid, int radius = 0) -> item*;
/** Item disassembling menu. */
auto disassemble(player& p) -> item*;
/** Gunmod installation menu. */
auto gun_to_modify(player& p, const item& gunmod) -> item*;
/** Book reading menu. */
auto read(player& pl) -> item*;
/** Menu for stealing stuff. */
auto steal(avatar& you, player& victim) -> item*;
/** Item activation menu. */
auto use(avatar& you) -> item*;
/** Item wielding/unwielding menu. */
auto wield(avatar& you) -> item*;
/** Item wielding/unwielding menu. */
auto holster(player& p, item& holster) -> item*;
/** Choosing a gun to saw down it's barrel. */
auto saw_barrel(player& p, item& tool) -> item*;
/** Choosing a gun to saw down its stock. */
auto saw_stock(player& p, item& tool) -> item*;
/** Choose item to wear. */
auto wear(player& p) -> item*;
/** Choose item to take off. */
auto take_off(avatar& you) -> item*;
/** Item cut up menu. */
auto salvage(player& p) -> item*;
/** Repair menu. */
auto repair(player& p, const repair_item_actor* actor, const item* main_tool) -> item*;
/** Bionic install menu. */
auto install_bionic(player& p, player& patient, bool surgeon = false) -> item*;
/** Bionic uninstall menu. */
auto uninstall_bionic(player& p, player& patient) -> item*;
/**Autoclave sterilize menu*/
auto sterilize_cbm(player& p) -> item*;
/*@}*/

} // namespace inv

} // namespace game_menus
