#pragma once

#include "catalua_type_operators.h"
#include "translations.h"
#include "type_id.h"

#include <string>
#include <vector>

class JsonObject;

struct construction_group {
    void load(const JsonObject& jo, const std::string& src);

    construction_group_str_id id;
    bool was_loaded = false;

    auto name() const -> std::string;

    static auto count() -> size_t;

    LUA_TYPE_OPS(construction_group, id);

private:
    translation _name;
};

namespace construction_groups {

auto get_all() -> const std::vector<construction_group>&;

} // namespace construction_groups
