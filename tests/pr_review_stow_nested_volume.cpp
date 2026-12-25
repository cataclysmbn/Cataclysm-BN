#include "../src/map/map.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "item.h"
#include "item_stack.h"
#include "map/utils/map_utils.h"
#include "state_helpers.h"
#include "type_id.h"

TEST_CASE("pr_review_stow_nested_volume", "[pr_review_stow_nested_volume]") {
    clear_all_state();
    auto& here = get_map();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(pos, ter_id("t_floor"));
    here.furn_set(pos, furn_id("f_cardboard_box"));
    here.i_clear(pos);
    here.add_item(pos, item::spawn("box_medium", calendar::start_of_cataclysm));
    here.add_item(pos, item::spawn("box_medium", calendar::start_of_cataclysm));

    map_funcs::take_down_deployed_furniture(pos, pos);

    const item* box = nullptr;
    for (const item* it : here.i_at(pos)) {
        if (it->typeId() == itype_id("box_large")) { box = it; }
    }
    REQUIRE(box != nullptr);
    CHECK(box->contents.item_size_modifier() <= box->get_container_capacity());
}
