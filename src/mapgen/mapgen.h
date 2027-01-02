#pragma once

#include "coordinates.h"
#include "json.h"
#include "mapgen_parameter.h"
#include "math/point.h"
#include "memory_fast.h"
#include "pimpl.h"
#include "regional_settings.h"
#include "type_id.h"
#include "utils/cata_variant.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class JsonArray;
class JsonMember;
class JsonObject;
class map;
class mapgen_constructor;
template <typename Id> class mapgen_value;
class mapgendata;
class mission;
struct json_source_location;
template <typename T> struct weighted_int_list;

using building_gen_pointer = void (*)(mapgendata&);

//////////////////////////////////////////////////////////////////////////
///// function pointer class; provides abstract referencing of
///// map generator functions written in multiple ways for per-terrain
///// random selection pool
class mapgen_function {
public:
    int weight;

protected:
    mapgen_function(const int w): weight(w) {}

public:
    virtual ~mapgen_function() = default;
    virtual void setup() {} // throws
    virtual void finalize_parameters() {}
    virtual void check(const std::string& /*oter_name*/) const {}

    virtual void generate(mapgendata&) = 0;
    virtual auto is_lua_generator() const -> bool { return false; }
    virtual auto get_mapgen_params(mapgen_parameter_scope) const -> mapgen_parameters { return {}; }
};

/////////////////////////////////////////////////////////////////////////////////
///// builtin mapgen
class mapgen_function_builtin: public virtual mapgen_function {
public:
    building_gen_pointer fptr;
    mapgen_function_builtin(building_gen_pointer ptr, int w = 1000)
        : mapgen_function(w),
          fptr(ptr) {}
    void generate(mapgendata& mgd) override;
};

/////////////////////////////////////////////////////////////////////////////////
///// json mapgen (and friends)
/*
 * Actually a pair of integers that can rng, for numbers that will never exceed INT_MAX
 */
struct jmapgen_int {
    int val;
    int valmax;
    jmapgen_int(int v): val(v), valmax(v) {}
    jmapgen_int(int v, int v2): val(v), valmax(v2) {}
    jmapgen_int(const point_rel_ms& p);
    /**
     * Throws as usually if the json is invalid or missing.
     */
    jmapgen_int(const JsonObject& jo, const std::string& tag);
    /**
     * Throws is the json is malformed (e.g. a string not an integer, but does not throw
     * if the member is just missing (the default values are used instead).
     */
    jmapgen_int(const JsonObject& jo, const std::string& tag, int def_val, int def_valmax);

    auto get() const -> int;
};

enum jmapgen_setmap_op {
    JMAPGEN_SETMAP_OPTYPE_POINT = 0,
    JMAPGEN_SETMAP_TER,
    JMAPGEN_SETMAP_FURN,
    JMAPGEN_SETMAP_TRAP,
    JMAPGEN_SETMAP_RADIATION,
    JMAPGEN_SETMAP_BASH,
    JMAPGEN_SETMAP_OPTYPE_LINE = 100,
    JMAPGEN_SETMAP_LINE_TER,
    JMAPGEN_SETMAP_LINE_FURN,
    JMAPGEN_SETMAP_LINE_TRAP,
    JMAPGEN_SETMAP_LINE_RADIATION,
    JMAPGEN_SETMAP_OPTYPE_SQUARE = 200,
    JMAPGEN_SETMAP_SQUARE_TER,
    JMAPGEN_SETMAP_SQUARE_FURN,
    JMAPGEN_SETMAP_SQUARE_TRAP,
    JMAPGEN_SETMAP_SQUARE_RADIATION
};

struct jmapgen_setmap {
    jmapgen_int x;
    jmapgen_int y;
    jmapgen_int x2;
    jmapgen_int y2;
    jmapgen_setmap_op op;
    jmapgen_int val;
    int chance;
    jmapgen_int repeat;
    int rotation;
    int fuel;
    int status;

    jmapgen_setmap(
        jmapgen_int ix, jmapgen_int iy, jmapgen_int ix2, jmapgen_int iy2, jmapgen_setmap_op iop,
        jmapgen_int ival, int ione_in = 1, jmapgen_int irepeat = jmapgen_int(1, 1),
        int irotation = 0, int ifuel = -1, int istatus = -1)
        : x(ix),
          y(iy),
          x2(ix2),
          y2(iy2),
          op(iop),
          val(ival),
          chance(ione_in),
          repeat(irepeat),
          rotation(irotation),
          fuel(ifuel),
          status(istatus) {}

    static auto default_rotate(const point_omt_ms& pt) -> point_omt_ms { return pt; }

    auto apply(
        const mapgendata& dat, const point_rel_ms& offset,
        std::function<point_omt_ms(const point_omt_ms&)> func = default_rotate) const -> bool;

    /**
     * checks if applying these objects to data would cause cause a collision with vehicles
     * on the same map
     **/
    auto has_vehicle_collision(const mapgendata& dat, const point_rel_ms& offset) const -> bool;
};

struct spawn_data {
    std::map<itype_id, jmapgen_int> ammo;
    std::vector<point> patrol_points_rel_ms;
};

/** Mapgen pieces will be applied in order of phases.  The phases are as
 * follows: */
enum class mapgen_phase {
    removal,
    terrain,
    furniture,
    default_,
    nested_mapgen,
    transform,
    faction_ownership,
};

inline auto operator<(const mapgen_phase l, const mapgen_phase r) -> bool {
    return static_cast<int>(l) < static_cast<int>(r);
}

/**
 * Basic mapgen object. It is supposed to place or do something on a specific square on the map.
 * Inherit from this class and implement the @ref apply function.
 *
 * Instructions for adding more mapgen things:
 * 1. create a new class inheriting from @ref jmapgen_piece.
 *   - It should have a constructor that a accepts a @ref JsonObject and initializes all it local
 *     members from it. On errors / invalid data, call @ref JsonObject::throw_error or similar.
 *   - Implement the @ref apply function to do the actual change on the map.
 * 2. Go into @ref mapgen_function_json::setup and look for the lines with load_objects, add a new
 *    line with your own class there. It should look like
 *    @code load_objects<your_own_class_from_step_1>( jo, "place_something" ); @endcode
 *    Use a descriptive name for "something", preferably matching the name of your class.
 * 3. Go into @ref mapgen_function_json::setup and look for the lines with load_place_mapings, add
 *    a new line with your class there. It should look like
 *    @code load_place_mapings<your_own_class_from_step_1>( jo, "something", format_placings );
 * @endcode Using the same "something" as in step 2 is preferred.
 *
 * For actual examples look at the commits that introduced the load_objects/load_place_mapings
 * lines (ignore the changes to the json files).
 */
class jmapgen_piece {
protected:
    jmapgen_piece(): repeat(1, 1) {}

public:
    virtual auto is_nop() const -> bool { return false; }
    virtual auto phase() const -> mapgen_phase { return mapgen_phase::default_; }
    /** Sanity-check this piece */
    virtual void check(const std::string& /*oter_name*/, const mapgen_parameters&) const {}

    virtual void merge_parameters_into(
        mapgen_parameters&, const std::string& /*outer_context*/) const {}

    virtual auto finalize() const -> void {}

    /** Place something on the map from mapgendata &dat, at (x,y). */
    virtual void apply(const mapgendata& dat, const jmapgen_int& x, const jmapgen_int& y) const = 0;
    virtual ~jmapgen_piece() = default;
    jmapgen_int repeat;
    virtual auto has_vehicle_collision(const mapgendata&, const point_rel_ms& /*offset*/) const
        -> bool {
        return false;
    }
};

/**
 * Where to place something on a map.
 */
class jmapgen_place {
public:
    jmapgen_place(): x(0, 0), y(0, 0), repeat(1, 1) {}
    jmapgen_place(const point_rel_ms& p): x(p.x()), y(p.y()), repeat(1, 1) {}
    jmapgen_place(const JsonObject& jsi);
    void offset(const point_rel_ms& offset);
    void edit(std::function<point_omt_ms(const point_omt_ms&)> func);
    jmapgen_int x;
    jmapgen_int y;
    jmapgen_int repeat;
};

// Strong typedef for strings used as map/palette keys
// Each key should be a UTF-8 string displayed in only one column (i.e.
// utf8_width of 1) but can contain multiple Unicode code points.
class map_key {
public:
    map_key(const std::string&);
    map_key(const JsonMember&);

    friend auto operator==(const map_key& l, const map_key& r) -> bool { return l.str == r.str; }

    std::string str;
};

namespace std {
template <> struct hash<map_key> {
    auto operator()(const map_key& k) const noexcept -> size_t {
        return hash<std::string>{}(k.str);
    }
};
} // namespace std

template <typename T> struct mapgen_constraint {
    mapgen_constraint(const std::string& name, const T& val): parameter_name(name), value(val) {}

    std::string parameter_name;
    T value;
};

class mapgen_palette {
public:
    palette_id id;

    /**
     * The mapping from character (key) to a list of things that should be placed. This is
     * similar to objects, but it uses key to get the actual position where to place things
     * out of the json "bitmap" (which is used to paint the terrain/furniture).
     */
    /// Pieces are shared with every mapgen function that uses the palette. Those are set
    /// up on several threads at once, hence the thread-safe pointers.
    using placing_map =
        std::unordered_map<map_key, std::vector<std::shared_ptr<const jmapgen_piece>>>;

    std::unordered_set<map_key> keys_with_terrain;
    placing_map format_placings;

    template <typename PieceType>
    /**
     * Load (append to format_placings) the places that should be put there.
     * member_name is the name of an optional object / array in the json object jsi.
     */
    void load_place_mapings(
        const JsonObject& jo, const std::string& member_name, placing_map& format_placings);

    void check();

    auto get_parameters() const -> const mapgen_parameters& { return parameters; }

    /**
     * Loads a palette object and returns it. Doesn't save it anywhere.
     */
    static auto load_temp(const JsonObject& jo, const std::string& src, const std::string& context)
        -> mapgen_palette;
    /**
     * Load a palette object and adds it to the global set of palettes.
     * If "palette" field is specified, those palettes will be loaded recursively.
     */
    static void load(const JsonObject& jo, const std::string& src);
    /** Unload all palettes. */
    static void reset();

    /**
     * Returns a palette with given id. If not found, debugmsg and returns a dummy.
     */
    static auto get(const palette_id& id) -> const mapgen_palette&;

    static void check_definitions();

private:
    mapgen_parameters parameters;

    // These would ideally be mapgen_value<palette_id> but because they get
    // transformed into parameters as an implementation detail it's easier
    // to just use std::string
    std::vector<mapgen_value<std::string>> palettes_used;

    static auto load_internal(
        const JsonObject& jo, const std::string& src, const std::string& context, bool require_id,
        bool allow_recur) -> mapgen_palette;

    struct add_palette_context {
        add_palette_context(const std::string& ctx, mapgen_parameters*);

        std::string context;
        std::vector<palette_id> ancestors;
        mapgen_parameters* parameters;
        std::vector<mapgen_constraint<palette_id>> constraints;
    };

    /**
     * Adds a palette to this one. New values take preference over the old ones.
     *
     * The ancestors parameter is a set of ids from all the palettes
     * currently being added, when this addition is triggered by the
     * addition of another palette which includes rh.  This allows for
     * detection of loops in palette references.
     */
    void add(const mapgen_value<std::string>& rh, const add_palette_context&);
    void add(const palette_id& rh, const add_palette_context&);
    void add(const mapgen_palette& rh, const add_palette_context&);
};

struct jmapgen_objects {

    jmapgen_objects(
        const point_rel_ms& offset, const point_rel_ms& mapsize, const point_rel_ms& tot_size);

    auto check_bounds(const jmapgen_place& place, const JsonObject& jso) -> bool;

    /// Places `piece` at `place`, keeping the piece alive.
    void add(const jmapgen_place& place, const std::shared_ptr<const jmapgen_piece>& piece);
    /// Keeps `piece` alive for as long as these objects, for use with the overload below.
    void own(const std::shared_ptr<const jmapgen_piece>& piece);
    /// Places `piece` at `place`. The piece has to be kept alive by @ref own.
    void add(const jmapgen_place& place, const jmapgen_piece& piece);

    /**
     * PieceType must be inheriting from jmapgen_piece. It must have constructor that accepts a
     * const JsonObject &as parameter. The function loads all objects from the json array and stores
     * them in @ref objects.
     */
    template <typename PieceType> void load_objects(JsonArray parray);

    /**
     * Loads the mapgen objects from the array inside of jsi. If jsi has no member of that name,
     * nothing is loaded and the function just returns.
     */
    template <typename PieceType>
    void load_objects(const JsonObject& jsi, const std::string& member_name);

    void check(const std::string& oter_name, const mapgen_parameters&) const;
    void finalize();

    void merge_parameters_into(mapgen_parameters&, const std::string& outer_context) const;
    /// Makes room for `count` more objects.
    void reserve(size_t count);

    void apply(const mapgendata& dat) const;
    static auto default_rotate(const point_omt_ms& pt) -> point_omt_ms { return pt; }
    void apply(
        const mapgendata& dat, const point_rel_ms& offset,
        std::function<point_omt_ms(const point_omt_ms&)> func = default_rotate) const;

    /**
     * checks if applying these objects to data would cause cause a collision with vehicles
     * on the same map
     **/
    auto has_vehicle_collision(const mapgendata& dat, const point_rel_ms& offset) const -> bool;

private:
    /**
     * Combination of where to place something and what to place.
     * Most pieces are placed on many squares, so they are owned once, by `pieces`.
     */
    using jmapgen_obj = std::pair<jmapgen_place, const jmapgen_piece*>;
    std::vector<jmapgen_obj> objects;
    /// The pieces of `objects`, in order of first use. Distinct once finalize() ran.
    std::vector<std::shared_ptr<const jmapgen_piece>> pieces;
    point_rel_ms m_offset;
    point_rel_ms mapgensize;
    point_rel_ms total_size;
};

class mapgen_function_json_base {
public:
    void merge_non_nest_parameters_into(mapgen_parameters&, const std::string& outer_context) const;
    auto check_inbounds(const jmapgen_int& x, const jmapgen_int& y, const JsonObject& jso) const
        -> bool;
    auto calc_index(const point_rel_ms& p) const -> size_t;
    auto has_vehicle_collision(const mapgendata& dat, const point_rel_ms& offset) const -> bool;

    /// File holding this mapgen's definition, or null if unknown.
    auto source_path() const -> const std::string*;
    /// Id of the mod that defined this mapgen, see @ref load_mapgen.
    std::string mod_source;
    /// Parses the definition unless that was done already. Throws on malformed JSON.
    void setup_common();

private:
    pimpl<json_source_location> jsrcloc;

protected:
    explicit mapgen_function_json_base(const json_source_location& jsrcloc);
    virtual ~mapgen_function_json_base();

    auto setup_common(const JsonObject& jo) -> bool;
    void setup_setmap(const JsonArray& parray);
    // Returns true if the mapgen qualifies at this point already
    virtual auto setup_internal(const JsonObject& jo) -> bool = 0;
    virtual void setup_setmap_internal() {}
    void finalize_parameters_common();

    void check_common(const std::string& oter_name) const;

    auto get_args(const mapgendata& md, mapgen_parameter_scope) const -> mapgen_arguments;

    std::set<flag_id> flags;
    bool is_ready;

    point_rel_ms m_offset;
    point_rel_ms mapgensize;
    point_rel_ms total_size;
    std::vector<jmapgen_setmap> setmap_points;

    jmapgen_objects objects;

    mapgen_parameters parameters;
};

class mapgen_function_json: public mapgen_function_json_base, public virtual mapgen_function {
public:
    void setup() override;
    void finalize_parameters() override;
    void check(const std::string& oter_name) const override;
    void generate(mapgendata&) override;
    auto get_mapgen_params(mapgen_parameter_scope) const -> mapgen_parameters override;
    mapgen_function_json(
        const json_source_location& jsrcloc, int w, const point_rel_omt& grid_offset,
        const point_rel_omt&);
    ~mapgen_function_json() override = default;

    ter_id fill_ter;
    oter_id predecessor_mapgen;

protected:
    auto setup_internal(const JsonObject& jo) -> bool override;

private:
    jmapgen_int rotation;
};

class update_mapgen_function_json: public mapgen_function_json_base {
public:
    explicit update_mapgen_function_json(const json_source_location& jsrcloc);
    ~update_mapgen_function_json() override = default;

    void setup();
    auto setup_update(const JsonObject& jo) -> bool;
    void finalize_parameters();
    void check(const std::string& oter_name) const;
    auto update_map(
        const tripoint_abs_omt& omt_pos, const tripoint_rel_ms& offset, mission* miss,
        bool verify = false) const -> bool;
    auto update_map(
        const mapgendata& md, const point_rel_ms& offset = point_rel_ms::zero(),
        bool verify = false) const -> bool;

protected:
    auto setup_internal(const JsonObject& /*jo*/) -> bool override;
    ter_id fill_ter;
};

class mapgen_function_json_nested: public mapgen_function_json_base {
public:
    void setup();
    void finalize_parameters();
    void check(const std::string& oter_name) const;
    explicit mapgen_function_json_nested(const json_source_location& jsrcloc);
    ~mapgen_function_json_nested() override = default;

    void nest(const mapgendata& md, const point_rel_ms& offset, const int rotation) const;

protected:
    auto setup_internal(const JsonObject& jo) -> bool override;

private:
    jmapgen_int rotation;
};

/////////////////////////////////////////////////////////
///// global per-terrain mapgen function lists
/*
 * Load mapgen function of any type from a json object
 */
auto load_mapgen_function(
    const JsonObject& jio, const point_rel_omt& offset, const point_rel_omt& total)
    -> std::shared_ptr<mapgen_function>;
void load_and_add_mapgen_function(
    const JsonObject& jio, const std::string& src, const std::string& id_base,
    const point_rel_omt& offset, const point_rel_omt& total);
void call_mapgen_function(std::string name, mapgendata& dat, bool nested, const point_rel_ms& pos);
/*
 * Load the above directly from a file via init, as opposed to riders attached to overmap_terrain.
 * Added check for oter_mapgen / oter_mapgen_weights key, multiple possible ( i.e., [ "house_w_1",
 * "duplex" ] )
 * @p src is the id of the mod being loaded. A definition with "override": true first drops the
 * definitions that other mods gave for the same id.
 */
void load_mapgen(const JsonObject& jo, const std::string& src);

/// The separate id namespaces of "mapgen" objects.
enum class mapgen_id_kind { om_terrain, nested, update };
/// Ids of the mods whose definitions are registered for @p id, in load order.
/// Overmap terrain definitions are only listed until @ref calculate_mapgen_weights.
auto get_mapgen_sources(mapgen_id_kind kind, const std::string& id) -> std::vector<std::string>;
void reset_mapgens();
/**
 * Attempts to register the build-in function @p key as mapgen for the overmap terrain @p key.
 * If there is no matching function, it does nothing (no error message) and returns -1.
 * Otherwise it returns the index of the added entry in the vector of @ref oter_mapgen.
 */
// @TODO this should go away. It is only used for old build-in mapgen. Mapgen should be done via
// JSON.
auto register_mapgen_function(const std::string& key) -> int;
/**
 * Check that @p key is present in @ref oter_mapgen.
 */
auto has_mapgen_for(const std::string& key) -> bool;
/*
 * Sets the above after init, and initializes mapgen_function_json instances as well
 */
/// Sets up all mapgen functions. `meanwhile`, if given, is run on the calling thread while
/// worker threads parse their JSON; it must leave the game data they read alone.
void calculate_mapgen_weights(const std::function<void()>& meanwhile = {}); // throws

void check_mapgen_definitions();

/// move to building_generation
enum room_type {
    room_null,
    room_closet,
    room_lobby,
    room_chemistry,
    room_teleport,
    room_goo,
    room_cloning,
    room_vivisect,
    room_bionics,
    room_dorm,
    room_living,
    room_bathroom,
    room_kitchen,
    room_bedroom,
    room_backyard,
    room_study,
    room_split
};

// helpful functions
auto connects_to(const oter_id& there, int dir) -> bool;
void line(
    mapgen_constructor* m, const ter_id& type, const point_omt_ms& p1, const point_omt_ms& p2);
void line_furn(
    mapgen_constructor* m, const furn_id& type, const point_omt_ms& p1, const point_omt_ms& p2);
void fill_background(mapgen_constructor* m, const ter_id& type);
void fill_background(mapgen_constructor* m, ter_id (*f)());
void square(
    mapgen_constructor* m, const ter_id& type, const point_omt_ms& p1, const point_omt_ms& p2);
void square(mapgen_constructor* m, ter_id (*f)(), const point_omt_ms& p1, const point_omt_ms& p2);
void square(
    mapgen_constructor* m, const weighted_int_list<ter_id>& f, const point_omt_ms& p1,
    const point_omt_ms& p2);
void square_furn(
    mapgen_constructor* m, const furn_id& type, const point_omt_ms& p1, const point_omt_ms& p2);
void rough_circle(mapgen_constructor* m, const ter_id& type, const point_omt_ms&, int rad);
void rough_circle_furn(mapgen_constructor* m, const furn_id& type, const point_omt_ms&, int rad);
void circle(mapgen_constructor* m, const ter_id& type, double x, double y, double rad);
void circle(mapgen_constructor* m, const ter_id& type, const point_omt_ms&, int rad);
void circle_furn(mapgen_constructor* m, const furn_id& type, const point_omt_ms&, int rad);
void add_corpse(mapgen_constructor* m, const point_omt_ms&);
