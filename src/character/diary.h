#pragma once

#include "character/character.h"
#include "character/skill.h"
#include "event/achievement.h"
#include "event/kill_tracker.h"
#include "event/stats_tracker.h"
#include "ui/ui.h"
#include "units/units.h"

#include <list>
#include <string>
#include <vector>


/// <summary>
/// diary page, to save current character progression
/// </summary>
struct diary_page {
    diary_page();
    virtual ~diary_page() = default;
    /*the text the player added to the page*/
    std::string m_text;
    /*turn the page was created*/
    time_point turn;
    /*player's position on overmap when writing the page*/
    std::string overmap_position_str;
    /*mission ids for completed/active and failed missions*/
    std::vector<int> mission_completed;
    std::vector<int> mission_active;
    std::vector<int> mission_failed;
    /*monster id and kill count of killed monster*/
    std::map<mtype_id, int> kills;
    /*names of killed npc's*/
    std::vector<std::string> npc_kills;
    /*gender*/
    bool male = false;
    /*base character stats*/
    int strength = 0;
    int dexterity = 0;
    int intelligence = 0;
    int perception = 0;
    /*traits id the character has*/
    std::vector<trait_id> traits;
    /*spells id with level the character has*/
    std::map<spell_id, int> known_spells;
    /*martial arts id the character has*/
    std::vector<matype_id> known_martial_arts;
    /*bionics id's the character has*/
    std::vector<bionic_id> bionics;
    /*skill id's with level the character has*/
    std::map<skill_id, int> skill_levels;
    /*maximal power level the character has*/
    units::energy max_power_level;
};

/// <summary>
/// diary is connected to the player avatar.
/// the player is able to add new pages, every page saves the current character progression and
/// shows the improvements compared to the previous pages the player is also able to add a text in
/// every page.
/// </summary>
class diary {
private:
    /*character name who owns the diary*/
    std::string owner;
    /*list of all pages added to the diary*/
    std::vector<std::unique_ptr<diary_page>> pages;

    /*current opened page*/
    int opened_page = 0; // NOLINT(cata-serialize)
    /*list of changes from opened page to previous page*/
    std::vector<std::string> change_list; // NOLINT(cata-serialize)
    /*maps description to position in change list*/
    std::map<int, std::string> desc_map; // NOLINT(cata-serialize)


public:
    diary();
    virtual ~diary() = default;
    /*static method to open a diary ui*/
    static void show_diary_ui(diary* c_diary);
    /*last entry in the diary, will be called after character death*/
    void death_entry();

    /*serialize and deserialize*/
    auto store() -> bool;
    void load();
    void serialize(std::ostream& fout);
    void deserialize(std::istream& fin);
    void deserialize(JsonIn& jsin);
    void serialize(JsonOut& jsout);

private:
    /*uses string_popup_window to edit the text on a page. Is not optimal,
    because it's just one line*/
    void edit_page_ui();
    /*uses editor window class to edit the text.*/
    void edit_page_ui(const std::function<catacurses::window()>& create_window);
    /*set page to be be shown in ui*/
    auto set_opened_page(int page_number) -> int;
    /*create a new page and adds current character progression*/
    void new_page();
    /*set page text*/
    void set_page_text(std::string text);
    /*delete current page*/
    void delete_page();

    /*returns a list with all pages by the its date*/
    auto get_pages_list() -> std::vector<std::string>;
    /*returns a list with all changes compared to the previous page*/
    auto get_change_list() -> std::vector<std::string>;
    /*returns a map corresponding to the change_list with descriptions*/
    auto get_desc_map() -> std::map<int, std::string>;

    /*returns pointer to current page*/
    auto get_page_ptr(int offset = 0) -> diary_page*;
    /*returns the text of opened page*/
    auto get_page_text() -> std::string;
    /*returns text for head of page*/
    auto get_head_text() -> std::vector<std::string>;
    /*the following methods are used to fill the change_list and desc_map in comparison to the
     * previous page*/
    void skill_changes();
    void kill_changes();
    void trait_changes();
    void bionic_changes();
    void stat_changes();
    void mission_changes();
    void spell_changes();
    void martial_art_changes();
    void max_power_level_changes();

    /*exports the diary to a readable .md file. If it's the last export, it's exported to memorial
     * otherwise its exported to the world folder*/
    void export_to_md(bool last_export = false);
    /*method for adding changes to the changelist. with the possibility to connect a description*/
    void add_to_change_list(const std::string& entry, const std::string& desc = "");
};
