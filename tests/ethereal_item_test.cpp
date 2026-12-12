#include "catch/catch.hpp"
#include "coordinates.h"
#include "flag.h"
#include "item.h"
#include "state_helpers.h"

/// Checks that a gun with a temporary gunmod is not temporary. A spell can spawn a gunmod with
/// the ETHEREAL_ITEM flag. The game removes such an item when its timer ends. The test attaches a
/// mod with 5 turns left to `test_compbow`. After 1 turn, the gun and the mod stay. After 10 more
/// turns, the gun stays and the mod is gone.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/11197
TEST_CASE("keeps a gun when its temporary gunmod expires", "[item][gunmod][ethereal]") {
    clear_all_state();
    auto gun = item::spawn("test_compbow");
    auto mod = item::spawn("test_mod_mult");
    mod->set_var("ethereal", 5);
    mod->set_flag(flag_ETHEREAL_ITEM);
    REQUIRE(gun->is_gunmod_compatible(*mod).success());
    gun->put_in(std::move(mod));

    gun = item::process(std::move(gun), nullptr, tripoint_bub_ms::zero(), false, 1);
    REQUIRE(gun);
    CHECK(gun->gunmods().size() == 1);

    gun = item::process(std::move(gun), nullptr, tripoint_bub_ms::zero(), false, 10);
    REQUIRE(gun);
    CHECK(gun->gunmods().empty());
}
