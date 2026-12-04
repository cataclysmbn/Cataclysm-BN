#pragma once

#include "math/coordinates.h"
#include "units/units.h"
#include "utils/ret_val.h"
#include "utils/type_id.h"

#include <map>
#include <set>
#include <unordered_map>
#include <vector>

class Character;
class inventory;
class item;
class material_type;
class player;
class JsonIn;

struct quality;
struct tripoint;


namespace salvage {

using quality_cache = std::map<quality_id, std::map<int, int>>;

enum class q_result { yes, ignore, abort, skip, fail };

auto try_salvage(const item&, quality_cache&) -> ret_val<bool>;

auto minimal_weight_to_cut(const item& it) -> units::mass;

/// <summary>
/// Returns a map of salvage results for the given item.
/// The map contains resulting item types and their respective amounts.
/// </summary>
/// <param name="target">Salvaged item</param>
auto salvage_results(const item& target) -> std::unordered_map<itype_id, float>;

void complete_salvage(Character& who, item& cut, tripoint_abs_ms pos);

auto moves_to_salvage(const item& target) -> int;

auto has_salvage_tools(quality_cache&, const material_id& material) -> bool;
auto has_salvage_tools(quality_cache&, const item& item, bool strict = false) -> bool;
auto menu_salvage_single(player& you) -> bool;
auto prompt_salvage_single(Character& who, item& target) -> bool;
auto salvage_single(Character& who, item& target) -> bool;
auto salvage_all(Character& who) -> bool;

void populate_salvage_materials(quality& q);
}; // namespace salvage
