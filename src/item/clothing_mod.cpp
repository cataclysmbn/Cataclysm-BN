#include "item/clothing_mod.h"

#include "debug.h"
#include "item.h"
#include "json.h"
#include "type_id_implement.h"
#include "utils/enum_conversions.h"
#include "utils/generic_factory.h"
#include "utils/string_id.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace {

auto clothing_mods_by_type = std::map<clothing_mod_type, std::vector<clothing_mod>>{};

class clothing_mod_factory: public generic_factory<clothing_mod> {
    using generic_factory<clothing_mod>::generic_factory;
    void reset() override {
        generic_factory<clothing_mod>::reset();
        clothing_mods_by_type.clear();
    }
};

auto all_clothing_mods = clothing_mod_factory("Clothing mod", "clothing_mod");

} // namespace

IMPLEMENT_STRING_AND_INT_IDS(clothing_mod, all_clothing_mods);

namespace io {

template <> auto enum_to_string<clothing_mod_type>(clothing_mod_type data) -> std::string {
    switch (data) {
        // *INDENT-OFF*
        case clothing_mod_type_acid:
            return "acid";
        case clothing_mod_type_fire:
            return "fire";
        case clothing_mod_type_bash:
            return "bash";
        case clothing_mod_type_cut:
            return "cut";
        case clothing_mod_type_bullet:
            return "bullet";
        case clothing_mod_type_encumbrance:
            return "encumbrance";
        case clothing_mod_type_warmth:
            return "warmth";
        case clothing_mod_type_storage:
            return "storage";
        case clothing_mod_type_invalid:
            return "invalid";
        // *INDENT-ON*
        case num_clothing_mod_types:
            break;
    }
    debugmsg("Invalid mod type value '%d'.", data);
    return "invalid";
}

} // namespace io

void clothing_mod::load(const JsonObject& jo, const std::string&) {
    mandatory(jo, was_loaded, "flag", flag);
    mandatory(jo, was_loaded, "item", item_string);
    mandatory(jo, was_loaded, "implement_prompt", implement_prompt);
    mandatory(jo, was_loaded, "destroy_prompt", destroy_prompt);
    optional(jo, was_loaded, "restricted", restricted, false);
    optional(jo, was_loaded, "use_base_material", use_base_material, false);

    for (const JsonObject mv_jo : jo.get_array("mod_value")) {
        mod_value mv;
        std::string temp_str;
        mandatory(mv_jo, was_loaded, "type", temp_str);
        mv.type = io::string_to_enum<clothing_mod_type>(temp_str);
        mandatory(mv_jo, was_loaded, "value", mv.value);
        optional(mv_jo, was_loaded, "round_up", mv.round_up);
        for (const JsonValue entry : mv_jo.get_array("proportion")) {
            const std::string& str = entry.get_string();
            if (str == "thickness") {
                mv.thickness_propotion = true;
            } else if (str == "volume") {
                mv.volume_propotion = true;
            } else if (str == "coverage") {
                mv.coverage_propotion = true;
            } else {
                entry.throw_error(R"(Invalid value, valid are: "coverage" and "thickness")");
            }
        }
        mod_values.push_back(mv);
    }
}

auto clothing_mod::get_mod_val(const clothing_mod_type& type, const item& it) const -> float {
    const int thickness = it.get_thickness();
    const int coverage = it.get_avg_coverage();
    // This way ensures that items under a liter won't truncate down to 0 before it can reach
    // round_up
    const float vol = it.base_volume() / 1_ml / 1000.0f;
    float result = 0.0f;
    for (const mod_value& mv : mod_values) {
        if (mv.type == type) {
            float tmp = mv.value;
            if (mv.thickness_propotion) { tmp *= thickness; }
            if (mv.volume_propotion) { tmp *= vol; }
            if (mv.coverage_propotion) { tmp *= coverage / 100.0f; }
            if (mv.round_up) { tmp = std::ceil(tmp); }
            result += tmp;
        }
    }
    return result;
}

auto clothing_mod::has_mod_type(const clothing_mod_type& type) const -> bool {
    for (auto& mv : mod_values) {
        if (mv.type == type) { return true; }
    }
    return false;
}

auto clothing_mod::count() -> size_t { return all_clothing_mods.size(); }

auto clothing_mods::get_all() -> const std::vector<clothing_mod>& {
    return all_clothing_mods.get_all();
}

auto clothing_mods::get_all_with(clothing_mod_type type) -> const std::vector<clothing_mod>& {
    const auto iter = clothing_mods_by_type.find(type);
    if (iter != clothing_mods_by_type.end()) {
        return iter->second;
    } else {
        // Build cache
        std::vector<clothing_mod> list;
        for (auto& cm : get_all()) {
            if (cm.has_mod_type(type)) { list.push_back(cm); }
        }
        clothing_mods_by_type.emplace(type, std::move(list));
        return clothing_mods_by_type[type];
    }
}

auto clothing_mods::string_from_clothing_mod_type(clothing_mod_type type) -> std::string {
    return io::enum_to_string<clothing_mod_type>(type);
}
