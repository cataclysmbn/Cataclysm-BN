#include "enchantment_flag.h"

#include "assign.h"
#include "debug.h"
#include "generic_factory.h"
#include "generic_factory_implement.h"
#include "generic_readers.h"
#include "type_id_implement.h"

#include <optional>
#include <vector>

namespace {
generic_factory<enchantment_flag> all_enchantment_flags("Enchantment flags");
}

IMPLEMENT_GENERIC_FACTORY(
    enchantment_flag, all_enchantment_flags, load_enchantment_flags, TRUE, FALSE, FALSE);

void enchantment_flag::load(const JsonObject& jo, const std::string& /*src*/) {
    mandatory(jo, was_loaded, "info", info);
    optional(jo, was_loaded, "conflicts", conflicts, auto_flags_reader<enchantment_flag_id>{});
    optional(jo, was_loaded, "parents", parents, auto_flags_reader<enchantment_flag_id>{});
}

void enchantment_flag::check() const {
    for (const auto& ench_flag : conflicts) {
        if (!ench_flag.is_valid()) {
            debugmsg("Enchantment flag %s has invalid enchantment flag conflict %s.", id.str(),
                     ench_flag.str());
        }
    }
}

auto enchantment_flag::get_parents() const -> std::set<enchantment_flag_id> {
    auto res = std::set<enchantment_flag_id>();
    if (!parents.empty()) {
        for (auto parent : parents) {
            res.insert(parent);
            auto more_parents = parent->get_parents();
            res.insert(more_parents.begin(), more_parents.end());
        }
    }
    return res;
}
