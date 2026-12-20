#include "item/sealed_charges.h"

#include <algorithm>

auto sealed_charges::unseal_used() const -> void {
    for (const auto& [container, charges] : entries) {
        if (container->charges_of(what) < charges) { container->on_contents_changed(); }
    }
}

auto sealed_charges::is_sealed(const item& container) const -> bool {
    return std::ranges::any_of(entries, [&container](const entry& e) {
        return e.container == &container;
    });
}

auto sealed_charges::has_sealed_ancestor(const item& it) const -> bool {
    for (auto* parent = it.parent_item(); parent != nullptr; parent = parent->parent_item()) {
        if (is_sealed(*parent)) { return true; }
    }
    return false;
}

namespace {

struct charge_candidate {
    item* it;
    bool sealed;
};

auto should_consume_first(const charge_candidate& lhs, const charge_candidate& rhs) -> bool {
    if (lhs.sealed != rhs.sealed) { return !lhs.sealed; }
    if (!lhs.it->goes_bad() || !rhs.it->goes_bad()) { return false; }
    return lhs.it->birthday() < rhs.it->birthday();
}

} // namespace

auto consume_preferred_charges(
    const run_pass_callback& run_pass, const sealed_charges& sealed, const itype_id& what, int& qty,
    const std::function<bool(const item&)>& filter, std::vector<detached_ptr<item>>& used) -> void {
    while (qty > 0) {
        charge_candidate best{.it = nullptr, .sealed = false};
        run_pass([&](detached_ptr<item>&& e) {
            if (e->is_tool()) { return VisitResponse::SKIP; }
            if (!e->count_by_charges() || e->typeId() != what || !filter(*e)) {
                return VisitResponse::NEXT;
            }
            const charge_candidate candidate{.it = &*e, .sealed = sealed.has_sealed_ancestor(*e)};
            if (best.it == nullptr || should_consume_first(candidate, best)) { best = candidate; }
            return VisitResponse::NEXT;
        });
        if (best.it == nullptr) { return; }

        if (best.it->charges > qty) {
            best.it->charges -= qty;
            best.it->invalidate_processing_cache_upwards();
            auto split = item::spawn(*best.it);
            split->charges = qty;
            used.push_back(std::move(split));
            qty = 0;
            return;
        }

        auto* target = best.it;
        auto consumed = false;
        run_pass([&](detached_ptr<item>&& e) {
            if (consumed) { return VisitResponse::ABORT; }
            if (&*e != target) { return VisitResponse::NEXT; }
            consumed = true;
            qty -= e->charges;
            used.push_back(std::move(e));
            return VisitResponse::SKIP;
        });
        if (!consumed) { return; }
    }
}
