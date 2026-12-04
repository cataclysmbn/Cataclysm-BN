#pragma once

#include "utils/translations.h"
#include "utils/type_id.h"

#include <string>
#include <vector>

class JsonObject;

struct construction_group {
    void load(const JsonObject& jo, const std::string& src);

    construction_group_str_id id;
    bool was_loaded = false;

    auto name() const -> std::string;

    static auto count() -> size_t;

private:
    translation _name;
};

namespace construction_groups {

void load(const JsonObject& jo, const std::string& src);
void reset();

auto get_all() -> const std::vector<construction_group>&;

} // namespace construction_groups
