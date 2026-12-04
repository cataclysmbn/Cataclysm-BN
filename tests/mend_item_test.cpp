#include "activity/activity_handlers.h"
#include "activity/player_activity.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "item/fault.h"
#include "item/item.h"
#include "state_helpers.h"
#include "utils/flag.h"
#include "utils/type_id.h"

/// Checks that cleaning a fouled gun adds the unlubricated fault only to a gun that needs lube.
/// The avatar holds a Glock 19 with the "fault_gun_dirt" fault, a screwdriver, a pipe cleaner,
/// vinegar and a rag, and finishes the "Clean gun" mending method. A gun with the NEEDS_NO_LUBE
/// flag ends with no faults. A gun without it ends with "fault_gun_unlubricated".
/// The mend menu reads the same result from fault_left_on for its "Turns into" line.
TEST_CASE("cleaning_a_gun_that_needs_no_lube_leaves_it_lubricated", "[mending]") {
    const auto needs_no_lube = GENERATE(true, false);
    CAPTURE(needs_no_lube);
    clear_all_state();
    auto& you = get_avatar();
    you.i_add(item::spawn("screwdriver"));
    you.i_add(item::spawn("pipe_cleaner"));
    you.i_add(item::spawn("vinegar", calendar::turn, 4));
    you.i_add(item::spawn("rag"));

    auto gun = item::spawn("glock_19");
    if (needs_no_lube) { gun->set_flag(flag_NEEDS_NO_LUBE); }
    gun->faults.emplace("fault_gun_dirt");
    auto& target = you.i_add(std::move(gun));
    const auto* clean =
        fault_id("fault_gun_dirt")->find_mending_method("mend_fault_gun_dirt_clean");
    CHECK(clean->fault_left_on(target).has_value() == !needs_no_lube);

    auto act = player_activity(activity_id("ACT_MEND_ITEM"));
    act.name = "fault_gun_dirt";
    act.str_values.emplace_back("mend_fault_gun_dirt_clean");
    act.targets.emplace_back(target);
    activity_handlers::mend_item_finish(&act, &you);

    CHECK_FALSE(target.has_fault(fault_id("fault_gun_dirt")));
    CHECK(target.has_fault(fault_id("fault_gun_unlubricated")) == !needs_no_lube);
}
