#include "avatar.h"
#include "avatar_functions.h"
#include "catch/catch.hpp"
#include "item.h"
#include "state_helpers.h"

/// Checks that unloading an empty holster that also holds ammo unloads the ammo. A relic with a
/// holster action and ammo that recharges showed "already empty" when its holster was empty. The
/// test gives `test_charged_sheath` 50 battery charges and an empty holster, and unloads it. The
/// sheath must have 0 charges after the unload.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/7234
TEST_CASE("unloads the ammo of an empty holster", "[item][unload][holster]") {
    clear_all_state();
    auto& you = get_avatar();
    auto sheath = item::spawn("test_charged_sheath");
    sheath->ammo_set(sheath->ammo_default(), 50);
    auto& held = you.i_add(std::move(sheath));
    REQUIRE(held.ammo_remaining() == 50);

    CHECK(avatar_funcs::unload_item(you, held));
    CHECK(held.ammo_remaining() == 0);
}
