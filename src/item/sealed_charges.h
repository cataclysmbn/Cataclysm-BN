#pragma once

#include "item.h"
#include "type_id.h"
#include "visitable.h"

#include <functional>
#include <vector>

/// Use it to open sealed containers after a recipe takes charges from them.
/// Create it with the owner of the charges and the item type before a use_charges call. Call
/// `unseal_used()` after the call. Example: a sealed glass jar that held 2 water and now holds 1
/// becomes an open glass jar. A sealed jar that still holds 2 water stays sealed.
class sealed_charges {
public:
    template <typename T>
    sealed_charges(const visitable<T>& owner, const itype_id& what): what(what) {
        const auto is_sealed = [](const item& it) { return it.is_non_resealable_container(); };
        for (auto* container : owner.items_with(is_sealed)) {
            entries.push_back({.container = container, .charges = container->charges_of(what)});
        }
    }
    /// Open each remembered container that now holds fewer charges.
    auto unseal_used() const -> void;
    auto is_sealed(const item& container) const -> bool;
    auto has_sealed_ancestor(const item& it) const -> bool;

private:
    struct entry {
        item* container;
        int charges;
    };
    itype_id what;
    std::vector<entry> entries;
};

using visit_callback = std::function<VisitResponse(detached_ptr<item>&&)>;
using run_pass_callback = std::function<void(const visit_callback&)>;

auto consume_preferred_charges(
    const run_pass_callback& run_pass, const sealed_charges& sealed, const itype_id& what, int& qty,
    const std::function<bool(const item&)>& filter, std::vector<detached_ptr<item>>& used) -> void;
