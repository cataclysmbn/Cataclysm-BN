#include "construction_group.h"

#include "generic_factory.h"
#include "json.h"
#include "type_id_implement.h"

namespace {
generic_factory<construction_group> all_construction_groups("construction groups");
} // namespace

IMPLEMENT_GENERIC_FACTORY(
    construction_group, all_construction_groups, load_construction_groups, FALSE, FALSE, FALSE)

void construction_group::load(const JsonObject& jo, const std::string&) {
    mandatory(jo, was_loaded, "name", _name);
}

auto construction_group::name() const -> std::string { return _name.translated(); }

auto construction_group::count() -> size_t { return all_construction_groups.size(); }
