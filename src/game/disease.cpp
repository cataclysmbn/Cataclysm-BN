#include "disease.h"

#include "assign.h"
#include "debug.h"
#include "generic_factory.h"
#include "generic_factory_implement.h"
#include "string_id.h"
#include "type_id_implement.h"

namespace {
generic_factory<disease_type> disease_factory("disease_type");
} // namespace

IMPLEMENT_GENERIC_FACTORY(disease_type, disease_factory, load_disease_type, TRUE, FALSE, FALSE)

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

void disease_type::check() const {
    if (!symptoms.is_valid()) {
        debugmsg("disease_type %s has invalid efftype_id %s in symptoms", id.c_str(),
                 symptoms.c_str());
    }
}
