#pragma once

#include "catalua_type_operators.h"
#include "translations.h"
#include "type_id.h"

#include <cstddef>
#include <string>
#include <vector>

class JsonObject;

struct construction_category {
    void load(const JsonObject& jo, const std::string& src);

    construction_category_id id;
    bool was_loaded = false;

    auto name() const -> std::string { return _name.translated(); }
    static auto count() -> size_t;

    LUA_TYPE_OPS(construction_category, id);

private:
    translation _name;
};

namespace construction_categories {

auto get_all() -> const std::vector<construction_category>&;

} // namespace construction_categories
