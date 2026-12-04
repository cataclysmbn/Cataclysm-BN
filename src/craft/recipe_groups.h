#pragma once

#include "utils/type_id.h"

#include <map>
#include <string>

class JsonObject;
class translation;

namespace recipe_group {

void load(const JsonObject& jo, const std::string& src);
void check();
void reset();

auto get_recipes_by_bldg(const std::string& bldg) -> std::map<recipe_id, translation>;
auto get_recipes_by_id(const std::string& id, const std::string& om_terrain_id = "ANY")
    -> std::map<recipe_id, translation>;
} // namespace recipe_group
