#include "perk.h"

#include "assign.h"
#include "debug.h"
#include "enchantments/enchantment.h"
#include "enums.h"
#include "generic_factory.h"
#include "generic_factory_implement.h"
#include "json.h"
#include "monster.h"
#include "mtype.h"
#include "type_id.h"
#include "type_id_implement.h"

#include <algorithm>
#include <optional>
#include <ranges>
#include <sstream>
#include <vector>

namespace {
generic_factory<perk> all_perks("Perks");
}

IMPLEMENT_GENERIC_FACTORY(perk, all_perks, load_perks, TRUE, TRUE, FALSE)

void perk::load(const JsonObject& jo, const std::string& /*src*/) {
    mandatory(jo, was_loaded, "name", name);
    mandatory(jo, was_loaded, "description", description);
    mandatory(jo, was_loaded, "category", category);
    optional(jo, was_loaded, "hidden", hidden, false);
    if (jo.has_array("enchantments")) {
        for (JsonObject jobj : jo.get_array("enchantments")) {
            enchantment ench;
            ench.load(jobj);
            if (!ench.id.is_empty()) { ench = ench.id.obj(); }
            add_enchantment(ench);
        }
    }
}

void perk::add_enchantment(enchantment& nench) {
    for (enchantment& ench : enchantments) {
        if (ench.add(nench)) { return; }
    }
    enchantments.emplace_back(enchantment(nench));
}

auto perk::get_enchantments() const -> std::vector<enchantment> { return enchantments; }

auto perk::is_hidden() const -> bool { return hidden; }

auto perk::get_name() const -> std::string { return name.translated(); }

auto perk::get_description() const -> std::string {
    std::ostringstream oss;
    oss << description.translated() << "\n";
    oss << "\n" << _("Effects:") << "\n";
    bool added_string = false;
    for (const enchantment& ench : enchantments) {
        for (const std::string& str : ench.get_effect_string(false)) {
            oss << "  " << str << "\n";
            added_string = true;
        }
    }
    return added_string ? oss.str() : description.translated();
}

auto perk::get_category() const -> std::string { return category.translated(); }

void perk::finalize() {
    for (enchantment& ench : enchantments) { ench.finalize(); }
}

void perk::check() const {
    for (const enchantment& ench : enchantments) { ench.check(); }
}

