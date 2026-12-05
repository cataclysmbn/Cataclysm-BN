#pragma once

#include <set>
#include <string>
#include <vector>

#include "catalua_type_operators.h"
#include "utils/string_id.h"
#include "translations.h"
#include "type_id.h"

class JsonObject;
class profession;
template<typename T>
class generic_factory;
class map_extra;

class scenario
{
    private:
        friend class string_id<scenario>;
        friend class generic_factory<scenario>;
        string_id<scenario> id;
        bool was_loaded = false;
        translation _name_male;
        translation _name_female;
        translation _description_male;
        translation _description_female;
        translation _start_name;

        bool blacklist = false; // If true, professions is a blacklist.
        bool extra_professions = false; // If true, professions add to default professions.
        std::vector<profession_id> professions; // as specified in JSON, verbatim

        /**
         * @ref permitted_professions populates this vector on the first call, which takes
         * a bit of work. On subsequent calls, this vector is returned.
        */
        mutable std::vector<profession_id> cached_permitted_professions;

        std::set<perk_id> _forced_perks;
        std::set<trait_id> _allowed_traits;
        std::set<trait_id> _forced_traits;
        std::set<trait_id> _forbidden_traits;
        std::set<bionic_id> _allowed_bionics;
        std::set<bionic_id> _forced_bionics;
        std::set<bionic_id> _forbidden_bionics;
        std::set<spell_id> _allowed_spells;
        std::set<spell_id> _forced_spells;
        std::set<spell_id> _forbidden_spells;
        bool _forbids_bionics;
        bool _forbids_spells;
        std::vector<start_location_id> _allowed_locs;
        int _point_cost = 0;
        std::set<std::string> flags; // flags for some special properties of the scenario
        string_id<map_extra> _map_extra;
        std::vector<mission_type_id> _missions;

        vproto_id _starting_vehicle = vproto_id::NULL_ID();

        void load( const JsonObject &jo, const std::string &src );
        bool scenario_traits_conflict_with_profession_traits( const profession &p ) const;

        std::vector<std::pair<mongroup_id, float>> _surround_groups;

    public:
        //these three aren't meant for external use, but had to be made public regardless
        scenario();
        static void load_scenario( const JsonObject &jo, const std::string &src );

        // these should be the only ways used to get at scenario
        static const scenario *generic(); // points to the generic, default profession
        // return a random scenario, weighted for use w/ random character creation
        static const scenario *weighted_random();
        static const std::vector<scenario> &get_all();

        // clear scenario map, every scenario pointer becomes invalid!
        static void reset();
        /** calls @ref check_definition for each scenario */
        static void check_definitions();
        /** Check that item definitions are valid */
        void check_definition() const;

        const string_id<scenario> &ident() const;
        std::string gender_appropriate_name( bool male ) const;
        std::string description( bool male ) const;
        start_location_id start_location() const;
        start_location_id random_start_location() const;
        std::string start_name() const;
        int start_location_count() const;
        int start_location_targets_count() const;

        vproto_id vehicle() const;

        const profession_id &weighted_random_profession() const;
        std::vector<profession_id> permitted_professions() const;

        bool traitquery( const trait_id &trait ) const;
        std::set<trait_id> get_locked_traits() const;
        bool is_locked_trait( const trait_id &trait ) const;
        bool is_forbidden_trait( const trait_id &trait ) const;

        /** Read access to the JSON-defined trait/bionic/spell lists, for UI and Lua. */
        auto allowed_traits() const -> const std::set<trait_id> &;
        auto forbidden_traits() const -> const std::set<trait_id> &;
        auto allowed_bionics() const -> const std::set<bionic_id> &;
        auto forbidden_bionics() const -> const std::set<bionic_id> &;
        auto allowed_spells() const -> const std::set<spell_id> &;
        auto forbidden_spells() const -> const std::set<spell_id> &;
        auto forced_spells() const -> const std::set<spell_id> &;
        auto get_flags() const -> const std::set<std::string> &;
        auto allowed_start_locations() const -> const std::vector<start_location_id> &;

        bool bionicquery( const bionic_id &bionic ) const;
        auto get_locked_bionics() const -> std::set<bionic_id>;
        bool is_locked_bionic( const bionic_id &bionic ) const;
        bool is_forbidden_bionic( const bionic_id &bionic ) const;
        bool forbids_bionics() const;

        bool spellquery( const spell_id &spell ) const;
        std::set<spell_id> get_locked_spells() const;
        bool is_forbidden_spell( const spell_id &spell ) const;
        bool forbids_spells() const;

        std::set<perk_id> get_perks() const;

        bool allowed_start( const start_location_id &loc ) const;
        signed int point_cost() const;
        bool has_map_extra() const;
        const string_id<map_extra> &get_map_extra() const;

        /**
         * Returns "All", "Limited", or "Almost all" (translated)
         * This is used by newcharacter.cpp
        */
        std::string prof_count_str() const;

        // Is this scenario blacklisted?
        bool scen_is_blacklisted() const;

        /** Such as a seasonal start, fiery start, surrounded start, etc. */
        bool has_flag( const std::string &flag ) const;

        /**
         *
         */
        bool can_pick( const scenario &current_scenario, int points ) const;

        const std::vector<mission_type_id> &missions() const;

        const std::vector<std::pair<mongroup_id, float>> &surround_groups() const;

        LUA_TYPE_OPS( scenario, id );
};

struct scen_blacklist {
    std::set<string_id<scenario>> whitelist_scenarios;
    std::set<string_id<scenario>> blacklist_scenarios;
    std::set<string_id<scenario>> allowed_scenarios;

    static void load_scen_blacklist( const JsonObject &jo, const std::string &src );
    void load( const JsonObject &jo, const std::string & );
    void finalize();
};

void reset_scenarios_blacklist();

const scenario *get_scenario();
void set_scenario( const scenario *new_scenario );


