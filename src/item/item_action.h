#pragma once

#include "utils/translations.h"

#include <map>
#include <string>
#include <vector>

class item_action;
class player;
class item;
class JsonObject;

using item_action_id = std::string;
using item_action_map = std::map<item_action_id, item*>;
using action_map = std::map<item_action_id, item_action>;

class item_action {
public:
    translation name;
    item_action_id id;
};

class item_action_generator {
private:
    action_map item_actions;

public:
    static auto generator() -> item_action_generator& {
        static item_action_generator generator;

        return generator;
    }

    item_action_generator();
    ~item_action_generator();

    // Assigns items to actions they perform on use
    // Prefers items with smaller charge_per_use
    // "pseudos" are extra items not in player's inventory that should still be mapped
    auto map_actions_to_items(player& p) const -> item_action_map;
    auto map_actions_to_items(player& p, const std::vector<item*>& pseudos) const
        -> item_action_map;

    // Returns (translated) name of action
    auto get_action_name(const item_action_id& id) const -> std::string;

    auto action_exists(const item_action_id& id) const -> bool;
    auto get_action(const item_action_id& id) const -> const item_action&;

    auto get_item_action_map() const -> const action_map& { return item_actions; }

    void load_item_action(const JsonObject& jo);
    void check_consistency() const;
    void reset();
};
