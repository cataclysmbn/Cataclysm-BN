#include "../src/map/map.h"
#include "../src/map/mapdata.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "iexamine.h"
#include "inventory.h"
#include "item.h"
#include "itype.h"
#include "math/point.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>
#include <string>

/// Checks that a furniture tool with two ammo types uses the items of both. A player could not
/// load coal into a forge, because the forge only knew charcoal. Coal now has its own ammo type,
/// and `test_fuel_forge_tool` of `test_f_fuel_forge` takes charcoal and coal, as a forge does.
/// The test puts 30 charcoal and 20 coal in the forge. It expects the crafting inventory to count
/// 50 charges and crafting to use 40 of them, so one stack runs out and the other one pays the
/// rest. A direct use of the forge tool (5 charges for each use) then uses 5 more.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10973
TEST_CASE("uses every fuel of the ammo types of a furniture tool", "[crafting][furniture]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto forge = you.bub_pos() + point_east;
    g->m.furn_set(forge, furn_str_id("test_f_fuel_forge"));
    g->m.add_item(forge, item::spawn("charcoal", calendar::turn, 30));
    g->m.add_item(forge, item::spawn("coal_lump", calendar::turn, 20));
    const auto fuel_left = [&] {
        auto charges = 0;
        for (const auto* it : g->m.i_at(forge)) { charges += it->charges; }
        return charges;
    };

    you.invalidate_crafting_inventory();
    CHECK(you.crafting_inventory().charges_of(itype_id("test_fuel_forge_tool")) == 50);

    auto quantity = 40;
    g->m.use_charges(you.bub_pos(), 1, itype_id("test_fuel_forge_tool"), quantity);
    CHECK(quantity == 0);
    CHECK(fuel_left() == 10);

    iexamine::use_furn_fake_item(you, forge);
    CHECK(fuel_left() == 5);
}

/// Checks which charcoal furniture takes coal. Coal burns well in a forge or a kiln, but it is no
/// filter for water and its smoke spoils food. The test expects the reload list of a forge and a
/// kiln to show coal, and the list of a charcoal purifier and a smoking rack to show only charcoal.
/// The forge, kiln and purifier are TEST_DATA copies with the crafting tools of the game furniture.
TEST_CASE("takes coal only in a forge or a kiln", "[crafting][furniture]") {
    const auto takes = [](const std::string& furn, const std::string& fuel) {
        return std::ranges::
            any_of(furn_str_id(furn)->crafting_ammo_item_types(), [&](const itype& t) {
                return t.get_id() == itype_id(fuel);
            });
    };
    CHECK(takes("test_f_forge", "coal_lump"));
    CHECK(takes("test_f_clay_kiln", "coal_lump"));
    CHECK_FALSE(takes("test_f_char_purifier", "coal_lump"));
    CHECK_FALSE(takes("f_smoking_rack", "coal_lump"));
    CHECK(takes("test_f_char_purifier", "charcoal"));
}
