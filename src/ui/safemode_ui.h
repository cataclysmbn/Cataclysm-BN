#pragma once

#include "character/creature.h"
#include "utils/enums.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

class JsonIn;
class JsonOut;

class safemode {
private:
    enum Tabs : int { GLOBAL_TAB, CHARACTER_TAB, MAX_TAB };

    enum Categories : int { HOSTILE_SPOTTED, SOUND };

    class rules_class {
    public:
        std::string rule;
        bool active;
        bool whitelist;
        Attitude attitude;
        int proximity;
        Categories category;

        rules_class()
            : active(false),
              whitelist(false),
              attitude(Attitude::A_HOSTILE),
              proximity(0),
              category(Categories::HOSTILE_SPOTTED) {}
        rules_class(
            const std::string& rule_in, bool active_in, bool whitelist_in, Attitude attitude_in,
            int proximity_in, Categories cat)
            : rule(rule_in),
              active(active_in),
              whitelist(whitelist_in),
              attitude(attitude_in),
              proximity(proximity_in),
              category(cat) {}
    };

    class rule_state_class {
    public:
        rule_state state;
        int proximity;

        rule_state_class(): state(RULE_NONE), proximity(0) {}
        rule_state_class(rule_state state_in, int proximity_in, Categories)
            : state(state_in),
              proximity(proximity_in) {}
    };

    /**
     * The currently-active set of safemode rules, in a form that allows quick
     * lookup. When this is filled (by @ref safemode::create_rules()), every
     * monster existing in the game that matches a rule (either white- or blacklist)
     * is added as the key, with RULE_WHITELISTED or RULE_BLACKLISTED as the values.
     * safemode_rules[ 'creature name' ][ 'attitude' ].rule_state_class('rule_state', 'proximity')
     */
    std::unordered_map<std::string, std::array<rule_state_class, 3>> safemode_rules_hostile;
    std::vector<rules_class> safemode_rules_sound;

    /**
     * current rules for global and character tab
     */
    std::vector<rules_class> global_rules;
    std::vector<rules_class> character_rules;

    void test_pattern(int tab_in, int row_in);

    void load(bool is_character_in);
    auto save(bool is_character_in) -> bool;

    bool is_character = false;

    void create_rules();
    void add_rules(const std::vector<rules_class>& rules_in);
    void set_rule(const rules_class& rule_in, const std::string& name_in, rule_state rs_in);

public:
    std::string lastmon_whitelist;

    auto has_rule(const std::string& rule_in, Attitude attitude_in) -> bool;
    void add_rule(
        const std::string& rule_in, Attitude attitude_in, int proximity_in, rule_state state_in);
    void remove_rule(const std::string& rule_in, Attitude attitude_in);
    void clear_character_rules();
    auto check_monster(const std::string& creature_name_in, Attitude attitude_in, int proximity_in)
        const -> rule_state;

    auto is_sound_safe(const std::string& sound_name_in, int proximity_in) const -> bool;

    auto npc_type_name() -> std::string;

    void show();
    void show(const std::string& custom_name_in, bool is_safemode_in);

    auto save_character() -> bool;
    auto save_global() -> bool;
    void load_character();
    void load_global();

    auto empty() const -> bool;

    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);
};

auto get_safemode() -> safemode&;
