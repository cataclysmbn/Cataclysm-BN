#pragma once

#include "character/creature.h"
#include "utils/enums.h"

#include <array>
#include <map>
#include <string>

namespace distraction_manager {
class distraction_manager_gui {
public:
    auto save() -> bool;
    void load();
    void show();

    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);

    auto is_ignored(distraction_type& distract) -> bool;

    std::map<distraction_type, bool> distractions;
};
} // namespace distraction_manager

auto get_distraction_manager() -> distraction_manager::distraction_manager_gui&;
