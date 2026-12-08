#include "game/disease.h"

#include "debug.h"
#include "type_id_implement.h"
#include "utils/assign.h"
#include "utils/generic_factory.h"
#include "utils/string_id.h"

namespace {
generic_factory<disease_type> disease_factory("Disease Types", "disease_type");
} // namespace

IMPLEMENT_STRING_AND_INT_IDS(disease_type, disease_factory);

void disease_type::load(const JsonObject& jo, const std::string&) {
    disease_type new_disease;

    assign(jo, "id", id);
    assign(jo, "min_duration", min_duration);
    assign(jo, "max_duration", max_duration);
    assign(jo, "min_intensity", min_intensity);
    assign(jo, "max_intensity", max_intensity);
    assign(jo, "health_threshold", health_threshold);
    assign(jo, "symptoms", symptoms);

    JsonArray jsr = jo.get_array("affected_bodyparts");
    while (jsr.has_more()) {
        new_disease.affected_bodyparts.emplace(get_body_part_token(jsr.next_string()));
    }
}

auto disease_type::get_all() -> const std::vector<disease_type>& {
    return disease_factory.get_all();
}

void disease_type::check() const {
    const efftype_id& symp = symptoms;
    if (!symp.is_valid()) {
        debugmsg("disease_type %s has invalid efftype_id %s in symptoms", id.c_str(), symp.c_str());
    }
}
