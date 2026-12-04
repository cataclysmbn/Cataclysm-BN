#include "item/ammo.h"

#include "item/item.h"
#include "utils/debug.h"
#include "utils/json.h"
#include "utils/string_id.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <unordered_map>

static const itype_id itype_UPS("UPS");

namespace {
using ammo_map_t = std::unordered_map<ammotype, ammunition_type>;

auto all_ammunition_types() -> ammo_map_t& {
    static ammo_map_t the_map;
    return the_map;
}
} // namespace

void ammunition_type::load_ammunition_type(const JsonObject& jsobj) {
    ammunition_type& res = all_ammunition_types()[ammotype(jsobj.get_string("id"))];
    res.name_ = jsobj.get_string("name");
    jsobj.read("default", res.default_ammotype_, true);
}

/** @relates string_id */
template <> auto string_id<ammunition_type>::is_valid() const -> bool {
    return all_ammunition_types().contains(*this);
}

/** @relates string_id */
template <> auto string_id<ammunition_type>::obj() const -> const ammunition_type& {
    const auto& the_map = all_ammunition_types();

    const auto it = the_map.find(*this);
    if (it != the_map.end()) { return it->second; }

    debugmsg("Tried to get invalid ammunition: %s", c_str());
    static const ammunition_type null_ammunition{"null"};
    return null_ammunition;
}

void ammunition_type::reset() { all_ammunition_types().clear(); }

void ammunition_type::check_consistency() {
    for (const auto& ammo : all_ammunition_types()) {
        const auto& id = ammo.first;
        const auto& at = ammo.second.default_ammotype_;

        // TODO: these ammo types should probably not have default ammo at all.
        if (at == itype_UPS || at.str() == "components" || at.str() == "thrown") { continue; }

        if (!at.is_empty() && !at.is_valid()) {
            debugmsg("ammo type %s has invalid default ammo %s", id.c_str(), at.c_str());
        }
    }
}

auto ammunition_type::name() const -> std::string { return _(name_); }
