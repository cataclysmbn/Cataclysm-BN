#include "mapgen_color_palette.h"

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
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_position.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>

namespace {
generic_factory<MapgenColorPalette> all_palettes("Mapgen Palettes");
}

IMPLEMENT_STRING_AND_INT_IDS(MapgenColorPalette, all_palettes);

void MapgenColorPalette::load_palette(const JsonObject& jo, const std::string& src) {
    all_palettes.load(jo, src);
}

int MapgenColorPalette::next_id = 0;

auto MapgenColorPalette::define_new_palette(const JsonObject& obj) -> mpalette_id {
    MapgenColorPalette pal = MapgenColorPalette();
    pal.load(obj, "");
    pal.id = get_unique_id();
    all_palettes.insert(pal);
    return pal.id;
}

auto MapgenColorPalette::get_unique_id() -> mpalette_id {
    static const std::string unique_prefix = "\u01F7 ";
    while (true) {
        const mpalette_id new_group = mpalette_id(unique_prefix + std::to_string(next_id++));
        if (!new_group.is_valid()) { return new_group; }
    }
}
void MapgenColorPalette::load(const JsonObject& jo, const std::string&) {
    if (jo.has_bool("clear") && jo.get_bool("clear")) { colors.clear(); }
    for (const JsonValue colval : jo.get_array("colors")) {
        if (colval.test_object()) {
            const JsonObject col = colval.get_object();
            colors.add(col.get_string("color"), col.get_int("weight", 100));
        } else {
            colors.add(colval.get_string(), 100);
        }
    }
}

void MapgenColorPalette::check_definitions() { all_palettes.check(); }
void MapgenColorPalette::check() const {
    for (auto colorstr : colors) {
        std::optional<RGBColor> color = RGBColor::try_parse(colorstr.obj);
        if (!color) { debugmsg("Invalid Color %s in Mapgen Palette %s", colorstr.obj, id.str()); }
    }
}

auto MapgenColorPalette::pick_color(unsigned int seed) const -> std::optional<RGBColor> {
    std::string colorstr = *colors.pick(seed);
    std::optional<RGBColor> color = RGBColor::try_parse(colorstr);
    return color;
}

void MapgenColorPalette::reset() { all_palettes.reset(); }
