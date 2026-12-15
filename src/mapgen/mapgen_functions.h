#pragma once

#include "coordinates.h"
#include "type_id.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

class mapgen_constructor;
class mapgen_function;
class mapgendata;
class mission;
struct mapgen_parameters;
struct point;
struct tripoint;

using mapgen_id = std::string;
using mapgen_update_func = std::function<void(const tripoint_abs_omt& map_pos3, mission* miss)>;
class JsonObject;

enum class mapgen_result_status : int {
    not_generated,
    generated,
    needs_main_thread,
};

struct mapgen_result {
    mapgen_result_status status = mapgen_result_status::not_generated;
    std::shared_ptr<mapgen_function> selected_mapgen;

    auto is_generated() const -> bool { return status == mapgen_result_status::generated; }

    auto needs_main_thread() const -> bool {
        return status == mapgen_result_status::needs_main_thread;
    }
};

/**
 * Calculates the coordinates of a rotated point.
 * Should match the `mapgen_*` rotation.
 */
auto rotate_point(const tripoint_omt_ms& p, int rotations) -> tripoint_omt_ms;

auto terrain_type_to_nesw_array(oter_id terrain_type, bool array[4]) -> int;

using building_gen_pointer = void (*)(mapgendata&);
building_gen_pointer get_mapgen_cfunction(const std::string& ident);
auto grass_or_dirt() -> ter_id;
auto clay_or_sand() -> ter_id;

// helper functions for mapgen.cpp, so that we can avoid having a massive switch statement (sorta)
void mapgen_null(mapgendata& dat);
void mapgen_test(mapgendata& dat);
void mapgen_crater(mapgendata& dat);
void mapgen_field(mapgendata& dat);
void mapgen_forest(mapgendata& dat);
void mapgen_forest_trail_straight(mapgendata& dat);
void mapgen_forest_trail_curved(mapgendata& dat);
void mapgen_forest_trail_tee(mapgendata& dat);
void mapgen_forest_trail_four_way(mapgendata& dat);
void mapgen_hive(mapgendata& dat);
void mapgen_river_center(mapgendata& dat);
void mapgen_road(mapgendata& dat);
// void mapgen_bridge( mapgendata &dat );
void mapgen_railroad(mapgendata& dat);
void mapgen_railroad_bridge(mapgendata& dat);
void mapgen_highway(mapgendata& dat);
void mapgen_river_curved_not(mapgendata& dat);
void mapgen_river_straight(mapgendata& dat);
void mapgen_river_curved(mapgendata& dat);
void mapgen_river_shore(mapgendata& dat);
void mapgen_parking_lot(mapgendata& dat);
// void mapgen_cave( mapgendata &dat );
// void mapgen_cave_rat( mapgendata &dat );
void mapgen_cavern(mapgendata& dat);
void mapgen_rock(mapgendata& dat);
void mapgen_rock_partial(mapgendata& dat);
void mapgen_open_air(mapgendata& dat);
void mapgen_pd_border(mapgendata& dat);
void mapgen_rift(mapgendata& dat);
void mapgen_hellmouth(mapgendata& dat);
void mapgen_subway(mapgendata& dat);
void mapgen_sewer(mapgendata& dat);
void mapgen_tutorial(mapgendata& dat);
void mapgen_lake_shore(mapgendata& dat);

void mremove_trap(mapgen_constructor* m, const point_omt_ms&);
void mtrap_set(mapgen_constructor* m, const point_omt_ms&, trap_id type);
void madd_field(mapgen_constructor* m, const point_omt_ms&, field_type_id type, int intensity);

auto add_mapgen_update_func(const JsonObject& jo, bool& defer) -> mapgen_update_func;
auto run_mapgen_update_func(
    const std::string& update_mapgen_id, const tripoint_abs_omt& omt_pos, mission* miss = nullptr,
    bool cancel_on_collision = true) -> bool;
auto run_mapgen_update_func(
    const std::string& update_mapgen_id, mapgendata& dat, bool cancel_on_collision = true) -> bool;
auto run_mapgen_func(const std::string& mapgen_id, mapgendata& dat) -> bool;
auto pick_mapgen_func(const std::string& mapgen_id) -> std::shared_ptr<mapgen_function>;
/// Picks the mapgen function of the overmap tile @p omt from a seed of the tile, so that every
/// path and thread that makes the tile picks the same one. The map editor makes the tile with
/// mapgen_constructor::generate(), which picks from the game RNG, so that each regeneration can
/// show another variant.
auto pick_mapgen_func_at(const dimension_id& dim, const tripoint_abs_omt& omt)
    -> std::shared_ptr<mapgen_function>;
/// Whether mapgen_constructor::generate() is making the tile on this thread. Until it is done, the
/// tile is not in the mapbuffer, and trying to load it would generate it again without end.
auto is_generating_omt(const dimension_id& dim, const tripoint_abs_omt& omt) -> bool;
auto mapgen_function_needs_main_thread(const std::shared_ptr<mapgen_function>& func) -> bool;
auto mapgen_has_any_direct_lua_generator() -> bool;
auto mapgen_id_has_direct_lua_generator(const std::string& mapgen_id) -> bool;
auto get_changed_ids_from_update(const std::string& update_mapgen_id)
    -> std::pair<std::map<ter_id, int>, std::map<furn_id, int>>;
auto get_map_special_params(const std::string& mapgen_id) -> mapgen_parameters;

void resolve_regional_terrain_and_furniture(const mapgendata& dat);

namespace mapgen {

auto has_update_id(const mapgen_id& id) -> bool;

} // namespace mapgen
