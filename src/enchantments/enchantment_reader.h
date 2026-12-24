#pragma once

#include "enchantments/enchantment.h"
#include "generic_readers.h"
#include "type_id.h"

#include <map>
#include <string>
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
        if (jin.test_object()) {
            ench.load(jin.get_object());
            if (!ench.id.is_empty()) { ench = ench.id.obj(); }
        } else if (jin.test_string()) {
            ench = enchantment_id(jin.get_string()).obj();
        } else {
            jin.error("Expected one of object or string for inline enchantment.");
        }
        return ench;
    }
};
