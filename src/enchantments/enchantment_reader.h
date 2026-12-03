#pragma once

#include "enchantments/enchantment.h"
#include "generic_readers.h"
#include "type_id.h"

#include <iomanip>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class enchantment_reader: public generic_typed_reader<enchantment_reader> {
public:
    template <typename C> void insert_next(JsonIn& jin, C& container) const {
        enchantment ench = get_next(jin);
        const auto merged = std::ranges::any_of(container, [&](auto& oench) {
            return oench.add(ench);
        });
        if (!merged) { reader_detail::handler<C>().insert(container, ench); }
    }
    enchantment get_next(JsonIn& jin) const {
        auto ench = enchantment{};
        ench.load(jin.get_object());
        if (!ench.id.is_empty()) { ench = ench.id.obj(); }
        return ench;
    }
};
