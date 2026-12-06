#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "color.h"
#include "coordinates.h"
#include "memory_fast.h"
#include "math/point.h"
#include "utils/string_id.h"
#include "type_id.h"

class JsonIn;
class JsonObject;
class JsonOut;
class faction;
class item;
class map;
struct construction;

using faction_id = string_id<faction>;
static const faction_id your_fac( "your_followers" );
const std::string type_fac_hash_str = "__FAC__";
const std::string type_dim_hash_str = "__DIM__";

class zone_type
{
    private:
        std::string name_;
        std::string desc_;
        nc_color color_;
    public:

        zone_type_id id;
        bool was_loaded = false;

        zone_type() = default;
        explicit zone_type( const std::string &name, const std::string &desc,
                            nc_color color = c_yellow ) : name_( name ),
            desc_( desc ), color_( color ) {}

        std::string name() const;
        std::string desc() const;
        auto color() const -> nc_color;

        /// Loot zones that may be stored relative to the avatar.
        bool can_be_personal = false;

        static void reset_zones();
        static void load_zones( const JsonObject &jo, const std::string &src );
        void load( const JsonObject &jo, const std::string & );
        /**
         * All spells in the game.
         */
        static const std::vector<zone_type> &get_all();
        bool is_valid() const;
};

class zone_options
{
    public:
        virtual ~zone_options() = default;

        /* create valid instance for zone type */
        static shared_ptr_fast<zone_options> create( const zone_type_id &type );

        /* checks if options is correct base / derived class for zone type */
        static bool is_valid( const zone_type_id &type, const zone_options &options );

        /* derived classes must always return true */
        virtual bool has_options() const {
            return false;
        }

        /* query only necessary options at zone creation, one by one
         * returns true if successful, returns false if fails or canceled */
        virtual bool query_at_creation() {
            return true;
        }

        /* query options, first uilist should allow to pick an option to edit (if more than one)
         * returns true if something is changed, otherwise returns false */
        virtual bool query() {
            return false;
        }

        /* suggest a name for the zone, depending on options */
        virtual std::string get_zone_name_suggestion() const {
            return "";
        }

        /* vector of pairs of each option's description and value */
        virtual std::vector<std::pair<std::string, std::string>> get_descriptions() const {
            return std::vector<std::pair<std::string, std::string>>();
        }

        virtual void serialize( JsonOut & ) const {}
        virtual void deserialize( const JsonObject & ) {}
};

// mark option interface
class mark_option
{
    public:
        virtual ~mark_option() = default;

        virtual std::string get_mark() const = 0;
};

class plot_options : public zone_options, public mark_option
{
    private:
        itype_id mark;
        itype_id seed;

        enum query_seed_result {
            canceled,
            successful,
            changed,
        };

        query_seed_result query_seed();

    public:
        std::string get_mark() const override {
            return mark.str();
        }
        itype_id get_seed() const {
            return seed;
        }

        bool has_options() const override {
            return true;
        }

        bool query_at_creation() override;
        bool query() override;

        std::string get_zone_name_suggestion() const override;

        std::vector<std::pair<std::string, std::string>> get_descriptions() const override;

        void serialize( JsonOut &json ) const override;
        void deserialize( const JsonObject &jo_zone ) override;
};

class blueprint_options : public zone_options, public mark_option
{
    public:
        enum class blueprint_layout {
            rectangle_fill,
            rectangle_border,
            circle_fill,
            circle_border
        };

    private:
        // furn/ter id as string.
        std::string mark;
        construction_group_str_id group = construction_group_str_id::NULL_ID();
        construction_id index;
        blueprint_layout layout = blueprint_layout::rectangle_fill;

        enum query_con_result {
            canceled,
            successful,
            changed,
        };

        auto query_con() -> query_con_result;
        enum class query_layout_result {
            canceled,
            successful,
            changed,
        };
        auto query_layout() -> query_layout_result;

    public:
        std::string get_mark() const override {
            return mark;
        }
        construction_id get_index() const {
            return index;
        }

        bool has_options() const override {
            return true;
        }

        auto get_layout() const -> blueprint_layout {
            return layout;
        }

        construction_id get_final_construction(
            const std::vector<construction_id> &list_constructions,
            const construction_id &id,
            std::set<construction_id> &skip_index );

        bool query_at_creation() override;
        bool query() override;

        auto get_covered_points( const tripoint_abs_ms &start,
                                 const tripoint_abs_ms &end ) const -> std::vector<tripoint_abs_ms>;
        auto has_inside( const tripoint_abs_ms &start, const tripoint_abs_ms &end,
                         const tripoint_abs_ms &candidate ) const -> bool;

        std::string get_zone_name_suggestion() const override;

        std::vector<std::pair<std::string, std::string>> get_descriptions() const override;

        void serialize( JsonOut &json ) const override;
        void deserialize( const JsonObject &jo_zone ) override;
};

class loot_options : public zone_options, public mark_option
{
    private:
        // basic item filter.
        std::string mark;

        enum query_loot_result {
            canceled,
            successful,
            changed,
        };

        query_loot_result query_loot();

    public:
        std::string get_mark() const override {
            return mark;
        }

        bool has_options() const override {
            return true;
        }

        bool query_at_creation() override;
        bool query() override;

        std::string get_zone_name_suggestion() const override;

        std::vector<std::pair<std::string, std::string>> get_descriptions() const override;

        void serialize( JsonOut &json ) const override;
        void deserialize( const JsonObject &jo_zone ) override;
};

/// Which zones "Sort out my loot" is allowed to use for one run.
enum class loot_sort_selection : int {
    unrestricted = 0,
    regular_only = 1,
    personal_only = 2,
};

/**
 * These are zones the player can designate.
 */
class zone_data
{
    private:
        std::string name;
        zone_type_id type;
        faction_id faction;
        bool invert;
        bool enabled;
        bool is_vehicle;
        /// Rectangle is stored as an offset from the avatar and moves with them.
        bool is_personal;
        /// Disabled only for the current loot sort. Not saved.
        bool temporarily_disabled;
        dimension_id dim_id;
        tripoint_abs_ms start;
        tripoint_abs_ms end;
        tripoint_rel_ms personal_start;
        tripoint_rel_ms personal_end;
        /// Avatar absolute position captured when a personal sort is pinned.
        tripoint_abs_ms cached_shift;
        shared_ptr_fast<zone_options> options;

        auto personal_origin() const -> tripoint_abs_ms;

    public:
        zone_data() {
            type = zone_type_id( "" );
            invert = false;
            enabled = false;
            is_vehicle = false;
            is_personal = false;
            temporarily_disabled = false;
            dim_id = dimension_id();
            start = tripoint_abs_ms::zero();
            end = tripoint_abs_ms::zero();
            personal_start = tripoint_rel_ms::zero();
            personal_end = tripoint_rel_ms::zero();
            cached_shift = tripoint_abs_ms::zero();
            options = nullptr;
        }

        zone_data( const std::string &_name, const zone_type_id &_type, const faction_id &_faction,
                   bool _invert, const bool _enabled,
                   const tripoint_abs_ms &_start, const tripoint_abs_ms &_end,
                   shared_ptr_fast<zone_options> _options = nullptr ) {
            name = _name;
            type = _type;
            faction = _faction;
            invert = _invert;
            enabled = _enabled;
            is_vehicle = false;
            is_personal = false;
            temporarily_disabled = false;
            dim_id = dimension_id();
            start = _start;
            end = _end;
            personal_start = tripoint_rel_ms::zero();
            personal_end = tripoint_rel_ms::zero();
            cached_shift = tripoint_abs_ms::zero();

            // ensure that suplied options is of correct class
            if( _options == nullptr || !zone_options::is_valid( type, *_options ) ) {
                options = zone_options::create( type );
            } else {
                options = _options;
            }
        }

        // returns true if name is changed
        bool set_name();
        // returns true if type is changed
        bool set_type();
        void set_position( const std::pair<tripoint_abs_ms, tripoint_abs_ms> &position,
                           bool manual = true );
        void set_position( const std::pair<tripoint_rel_ms, tripoint_rel_ms> &position,
                           bool manual = true );
        void set_personal_bounds( const tripoint_rel_ms &start_arg, const tripoint_rel_ms &end_arg );
        void set_enabled( bool enabled_arg );
        void set_temporary_disabled( bool disabled_arg );
        void set_is_vehicle( bool is_vehicle_arg );
        void update_cached_shift( const tripoint_abs_ms &shift );
        void set_dimension( const dimension_id &dim_id_arg ) {
            dim_id = dim_id_arg;
        }

        static std::string make_type_hash( const zone_type_id &_type, const faction_id &_fac,
                                           const dimension_id &_dim ) {
            return _type.c_str() + type_fac_hash_str + _fac.c_str() + type_dim_hash_str + _dim.c_str();
        }
        static std::string make_type_hash( const zone_type_id &_type, const faction_id &_fac ) {
            return make_type_hash( _type, _fac, dimension_id() );
        }
        static zone_type_id unhash_type( const std::string &hash_type ) {
            size_t end = hash_type.find( type_fac_hash_str );
            if( end != std::string::npos && end < hash_type.size() ) {
                return zone_type_id( hash_type.substr( 0, end ) );
            }
            return zone_type_id( "" );
        }
        std::string get_name() const {
            return name;
        }
        const faction_id &get_faction() const {
            return faction;
        }
        const dimension_id &get_dimension() const { // *NOPAD*
            return dim_id;
        }
        std::string get_type_hash() const {
            return make_type_hash( type, faction, dim_id );
        }
        const zone_type_id &get_type() const {
            return type;
        }
        bool get_invert() const {
            return invert;
        }
        bool get_enabled() const {
            return enabled;
        }
        bool get_temporarily_disabled() const {
            return temporarily_disabled;
        }
        bool get_is_vehicle() const {
            return is_vehicle;
        }
        bool get_is_personal() const {
            return is_personal;
        }
        auto get_start_point() const -> tripoint_abs_ms;
        auto get_end_point() const -> tripoint_abs_ms;
        tripoint_abs_ms get_center_point() const;
        bool has_options() const {
            return options->has_options();
        }
        const zone_options &get_options() const {
            return *options;
        }
        zone_options &get_options() {
            return *options;
        }
        auto get_options_ptr() const -> shared_ptr_fast<zone_options> {
            return options;
        }
        auto has_inside( const tripoint_abs_ms &p ) const -> bool;
        void serialize( JsonOut &json ) const;
        void deserialize( JsonIn &jsin );
};

class zone_manager
{
    public:
        using ref_zone_data = std::reference_wrapper<zone_data>;
        using ref_const_zone_data = std::reference_wrapper<const zone_data>;

    private:
        static const int MAX_DISTANCE = 10;
        std::vector<zone_data> zones;
        //Containers for Revert functionality for Vehicle Zones
        //Pointer to added zone to be removed
        std::vector<zone_data *> added_vzones;
        //Copy of original data, pointer to the zone
        std::vector<std::pair<zone_data, zone_data *>> changed_vzones;
        //copy of original data to be re-added
        std::vector<zone_data> removed_vzones;

        std::map<zone_type_id, zone_type> types;
        std::unordered_map<std::string, std::unordered_set<tripoint_abs_ms>> area_cache;
        std::unordered_map<std::string, std::unordered_set<tripoint_abs_ms>> vzone_cache;
        loot_sort_selection applied_sort_mode = loot_sort_selection::unrestricted;
        bool sort_filter_active = false;
        bool personal_zones_pinned = false;
        tripoint_abs_ms pinned_shift = tripoint_abs_ms::zero();
        auto has_nonpersonal( const zone_type_id &type, const tripoint_abs_ms &where,
                              const faction_id &fac ) const -> bool;
        auto use_vehicle_zones() const -> bool;
        std::unordered_set<tripoint_abs_ms> get_point_set( const zone_type_id &type,
                const faction_id &fac = your_fac ) const;
        std::unordered_set<tripoint_abs_ms> get_vzone_set( const zone_type_id &type,
                const faction_id &fac = your_fac ) const;

        //Cache number of items already checked on each source tile when sorting
        std::unordered_map<tripoint, int> num_processed;

        zone_manager();
        ~zone_manager() = default;
        zone_manager( zone_manager && ) = default;
        zone_manager( const zone_manager & ) = default;
        zone_manager &operator=( zone_manager && ) = default;
        zone_manager &operator=( const zone_manager & ) = default;

    public:
        static zone_manager &get_manager();
        static void reset_manager();

        void add( const std::string &name, const zone_type_id &type, const faction_id &faction,
                  bool invert, bool enabled,
                  const tripoint_abs_ms &start, const tripoint_abs_ms &end,
                  shared_ptr_fast<zone_options> options = nullptr );
        /// Personal loot zone. `start` and `end` are offsets from the avatar.
        void add( const std::string &name, const zone_type_id &type, const faction_id &faction,
                  bool invert, bool enabled,
                  const tripoint_rel_ms &start, const tripoint_rel_ms &end,
                  shared_ptr_fast<zone_options> options = nullptr );
        const zone_data *get_zone_at( const tripoint_abs_ms &where, const zone_type_id &type,
                                      bool skip_personal = false ) const;
        void create_vehicle_loot_zone( class vehicle &vehicle, tripoint_mnt_veh mount_point,
                                       zone_data &new_zone );

        bool remove( zone_data &zone );
        /// Remove and save a dimension's zones; leave them intact if saving fails.
        auto remove_dimension_zones( const dimension_id &dim_id ) -> bool;

        unsigned int size() const {
            return zones.size();
        }
        const std::map<zone_type_id, zone_type> &get_types() const {
            return types;
        }
        std::string get_name_from_type( const zone_type_id &type ) const;
        bool has_type( const zone_type_id &type ) const;
        bool has_defined( const zone_type_id &type, const faction_id &fac = your_fac ) const;
        void cache_data( bool update_avatar = true );
        void cache_vzones();
        bool has( const zone_type_id &type, const tripoint_abs_ms &where,
                  const faction_id &fac = your_fac, bool skip_personal = false ) const;
        bool has_near( const zone_type_id &type, const tripoint_abs_ms &where, int range = MAX_DISTANCE,
                       const faction_id &fac = your_fac, bool skip_personal = false ) const;
        bool has_loot_dest_near( const tripoint_abs_ms &where ) const;
        bool custom_loot_has( const tripoint_abs_ms &where, const item *it,
                              bool skip_personal = false ) const;
        std::unordered_set<tripoint_abs_ms> get_near( const zone_type_id &type,
                const tripoint_abs_ms &where,
                int range = MAX_DISTANCE, const item *it = nullptr, const faction_id &fac = your_fac,
                bool skip_personal = false ) const;
        std::optional<tripoint_abs_ms> get_nearest( const zone_type_id &type, const tripoint_abs_ms &where,
                int range = MAX_DISTANCE, const faction_id &fac = your_fac ) const;
        zone_type_id get_near_zone_type_for_item( const item &it, const tripoint_abs_ms &where,
                int range = MAX_DISTANCE, bool skip_personal = false ) const;
        std::vector<zone_data> get_zones( const zone_type_id &type, const tripoint_abs_ms &where,
                                          const faction_id &fac = your_fac ) const;
        const zone_data *get_zone_at( const tripoint_abs_ms &where ) const;
        const zone_data *get_bottom_zone( const tripoint_abs_ms &where,
                                          const faction_id &fac = your_fac ) const;
        std::optional<std::string> query_name( const std::string &default_name = "" ) const;
        std::optional<zone_type_id> query_type( bool personal = false ) const;
        auto has_personal_zones() const -> bool;
        auto personal_zones_are_pinned() const -> bool;
        /// Limit one loot-sort run to regular or personal zones. Personal runs keep `pin`.
        void apply_sort_filter( loot_sort_selection mode, const tripoint_abs_ms &pin );
        /// Put zones back the way they were before a loot sort.
        void clear_sort_filter();
        void swap( zone_data &a, zone_data &b );
        void rotate_zones( map &target_map, int turns );
        // list of tripoints of zones that are loot zones only
        std::unordered_set<tripoint_abs_ms> get_point_set_loot( const tripoint_abs_ms &where, int radius,
                const faction_id &fac = your_fac ) const;
        std::unordered_set<tripoint_abs_ms> get_point_set_loot( const tripoint_abs_ms &where, int radius,
                bool npc_search, const faction_id &fac = your_fac ) const;

        // 'direct' access to zone_manager::zones, giving direct access was nono
        std::vector<ref_zone_data> get_zones( const faction_id &fac = your_fac );
        std::vector<ref_const_zone_data> get_zones( const faction_id &fac = your_fac ) const;

        bool save_zones();
        void load_zones();
        void zone_edited( zone_data &zone );
        void revert_vzones();
        void serialize( JsonOut &json ) const;
        void deserialize( JsonIn &jsin );
};

auto get_zone_covered_points( const zone_data &zone ) -> std::vector<tripoint_abs_ms>;

// Thread-safe deferred zone creation for background mapgen workers.
// Call defer_zone_add() from worker threads; call flush_deferred_zones()
// on the main thread each turn to apply pending additions.
void defer_zone_add( const std::string &name, const zone_type_id &type,
                     const faction_id &faction, bool invert, bool enabled,
                     const tripoint_abs_ms &start, const tripoint_abs_ms &end );
void flush_deferred_zones();
