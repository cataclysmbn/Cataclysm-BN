#include "item/sealed_charges.h"

auto sealed_charges::unseal_used() const -> void {
    for (const auto& [container, charges] : entries) {
        if (container->charges_of(what) < charges) { container->on_contents_changed(); }
    }
}
