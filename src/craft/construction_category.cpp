#include "construction_category.h"

#include "generic_factory.h"
#include "generic_factory_implement.h"
#include "int_id.h"
#include "json.h"
#include "string_id.h"
#include "type_id_implement.h"

#include <set>
#include <string>

namespace {
generic_factory<construction_category> all_construction_categories("construction categories");
} // namespace

IMPLEMENT_GENERIC_FACTORY(
    construction_category, all_construction_categories, load_all, FALSE, FALSE, FALSE);

void construction_category::load(const JsonObject& jo, const std::string&) {
    mandatory(jo, was_loaded, "name", _name);
}

auto construction_category::count() -> size_t { return all_construction_categories.size(); }
