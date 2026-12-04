#include "vehicle_palette.h"

#include "game/game_constants.h"
#include "map/map.h"
#include "math/point.h"
#include "math/rng.h"
#include "ui/hsv_color.h"
#include "units/units_angle.h"
#include "utils/debug.h"
#include "utils/generic_factory.h"
#include "utils/json.h"
#include "utils/memory_fast.h"
#include "utils/options.h"
#include "utils/string_id.h"
#include "utils/translations.h"
#include "utils/type_id.h"
#include "utils/type_id_implement.h"
#include "vehicle.h"
#include "vehicle_part.h"
#include "vpart_position.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>

namespace {
generic_factory<VehiclePalette> all_palettes("Vehicle Palettes");
}

IMPLEMENT_STRING_AND_INT_IDS(VehiclePalette, all_palettes);

void VehiclePalette::load_palette(const JsonObject& jo, const std::string& src) {
    all_palettes.load(jo, src);
}

void VehiclePalette::load(const JsonObject& jo, const std::string&) {
    if (jo.has_bool("clear") && jo.get_bool("clear")) {
        fuzzy_color_match.clear();
        colors.clear();
    }
    for (const JsonObject obj : jo.get_array("palette")) {
        for (const std::string& id : obj.get_string_array("fuzzy_ids")) {
            fuzzy_color_match[id] = colors.size();
        }
        auto weights = weighted_int_list<std::string>();
        for (const JsonObject col : obj.get_array("colors")) {
            weights.add(col.get_string("color"), col.get_int("weight"));
        }
        colors.push_back(weights);
    }
}

void VehiclePalette::check_definitions() { all_palettes.check(); }
void VehiclePalette::check() const {
    for (auto colorlist : colors) {
        for (auto colorstr : colorlist) {
            std::optional<RGBColor> color = RGBColor::try_parse(colorstr.obj);
            if (!color) {
                debugmsg("Invalid Color %s in Vehicle Palette %s", colorstr.obj, id.str());
            }
        }
    }
}

auto VehiclePalette::fuzzy_to_index(const vpart_id& id) const -> int {
    for (auto const& [fuzzy, index] : fuzzy_color_match) {
        if (id.str().contains(fuzzy) || id.str() == fuzzy) { return index; }
    }
    return -1;
}

auto VehiclePalette::pick_colors() const -> std::vector<RGBColor> {
    std::vector<RGBColor> result;
    for (const auto& colorlist : colors) {
        std::string colorstr = *colorlist.pick();
        std::optional<RGBColor> color = RGBColor::try_parse(colorstr);
        if (color) {
            result.push_back(*color);
        } else {
            debugmsg("Invalid Color %s in Vehicle Palette %s", colorstr, id);
        }
    }
    return result;
}

void VehiclePalette::reset() { all_palettes.reset(); }
