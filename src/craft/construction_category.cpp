#include "craft/construction_category.h"

#include "int_id.h"
#include "json.h"
#include "type_id_implement.h"
#include "utils/generic_factory.h"
#include "utils/string_id.h"

#include <set>
#include <string>

namespace {

generic_factory<construction_category> all_construction_categories(
    "construction categories", "construction_category");

} // namespace

IMPLEMENT_STRING_AND_INT_IDS(construction_category, all_construction_categories)

void construction_category::load(const JsonObject& jo, const std::string&) {
    mandatory(jo, was_loaded, "name", _name);
}

auto construction_category::count() -> size_t { return all_construction_categories.size(); }

auto construction_categories::get_all() -> const std::vector<construction_category>& {
    return all_construction_categories.get_all();
}
