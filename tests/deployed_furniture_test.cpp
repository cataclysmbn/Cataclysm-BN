#include "../src/map/map.h"
#include "catch/catch.hpp"
#include "game/game.h"
#include "item/item_stack.h"
#include "map/utils/map_utils.h"
#include "state_helpers.h"
#include "utils/debug.h"
#include "utils/type_id.h"

TEST_CASE("take_down_deployed_furniture_keeps_furniture_vars", "[iexamine][deployed_furniture]") {
    clear_all_state();
    auto& here = get_map();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(pos, ter_id("t_floor"));
    here.furn_set(pos, furn_id("f_cardboard_box"));
    here.i_clear(pos);
    here.furn_vars(pos)->set("test_var", "kept");

    const auto debug_msg = capture_debugmsg_during([&]() {
        map_funcs::take_down_deployed_furniture(pos, pos);
    });

    CHECK(debug_msg.empty());
    CHECK(here.furn(pos) == f_null);
    auto dropped_items = here.i_at(pos);
    REQUIRE(dropped_items.size() == 1);
    const auto& dropped_item = dropped_items.only_item();
    CHECK(dropped_item.typeId() == itype_id("box_large"));
    CHECK(dropped_item.get_var("test_var") == "kept");
}
