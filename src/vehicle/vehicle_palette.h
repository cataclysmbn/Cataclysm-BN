#pragma once

#include "mapgen/mapgen.h"
#include "math/weighted_list.h"
#include "ui/hsv_color.h"
#include "units/units_angle.h"
#include "utils/json.h"
#include "utils/string_id.h"
#include "utils/type_id.h"
#include "vehicle_group.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

/**
 *  This class is used for random vehicle color choices
 */
class VehiclePalette {
public:
    VehiclePalette() = default;

    static void load_palette(const JsonObject& jo, const std::string& src);

    void load(const JsonObject& jo, const std::string& src);

    void check() const;

    static void check_definitions();

    static void reset();

    auto fuzzy_to_index(const vpart_id& id) const -> int;

    auto pick_colors() const -> std::vector<RGBColor>;

    vpalette_id id;

    bool was_loaded;

private:
    std::vector<weighted_int_list<std::string>> colors;
    std::map<std::string, int> fuzzy_color_match;
};
