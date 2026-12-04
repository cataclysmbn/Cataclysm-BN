#include "catch/catch.hpp"
#include "character/avatar.h"
#include "character/player.h"
#include "game/game.h"
#include "item/item.h"
#include "item/itype.h"
#include "item/iuse.h"
#include "math/coordinates.h"
#include "monster/monster.h"
#include "monster/mtype.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "utils/string_id.h"
#include "utils/type_id.h"

#include <climits>
#include <memory>

static auto find_adjacent_monster(const tripoint_bub_ms& pos) -> monster* {
    tripoint_bub_ms target = pos;
    for (target.x() = pos.x() - 1; target.x() <= pos.x() + 1; target.x()++) {
        for (target.y() = pos.y() - 1; target.y() <= pos.y() + 1; target.y()++) {
            if (target == pos) { continue; }
            if (monster* const candidate = g->critter_at<monster>(target)) { return candidate; }
        }
    }
    return nullptr;
}

TEST_CASE("manhack", "[iuse_actor][manhack]") {
    clear_all_state();
    player& dummy = get_avatar();

    g->clear_zombies();
    detached_ptr<item> det =
        item::spawn("bot_manhack", calendar::start_of_cataclysm, item::default_charges_tag{});
    item& test_item = *det;
    dummy.i_add(std::move(det));

    int test_item_pos = dummy.inv_position_by_item(&test_item);
    REQUIRE(test_item_pos != INT_MIN);

    monster* new_manhack = find_adjacent_monster(dummy.bub_pos());
    REQUIRE(new_manhack == nullptr);

    dummy.invoke_item(&test_item);

    test_item_pos = dummy.inv_position_by_item(&test_item);
    REQUIRE(test_item_pos == INT_MIN);

    new_manhack = find_adjacent_monster(dummy.bub_pos());
    REQUIRE(new_manhack != nullptr);
    REQUIRE(new_manhack->type->id == mtype_id("mon_manhack"));
    g->clear_zombies();
}

/// Checks that a tool with contents is not deployed as furniture. Deploying uses up the tool, so a
/// metal charcoal kiln holding 10 units of water would lose the water. The filled kiln fails
/// can_use, the empty kiln passes.
TEST_CASE("deploying_a_filled_kiln_is_refused", "[iuse_actor]") {
    clear_avatar();
    auto& you = get_avatar();
    auto& held = you.i_add(item::spawn("metal_charcoal_kiln"));
    const auto* deploy = held.type->get_use("deploy_furn")->get_actor_ptr();
    CHECK(deploy->can_use(you, held, false, you.bub_pos()).success());
    held.put_in(item::spawn("water", calendar::turn, 10));
    CHECK_FALSE(deploy->can_use(you, held, false, you.bub_pos()).success());
}
