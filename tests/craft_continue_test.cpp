#include "avatar.h"
#include "catch/catch.hpp"
#include "item.h"
#include "recipe.h"
#include "state_helpers.h"
#include "type_id.h"

#include <vector>

namespace {

/// Returns a paused craft of the `id` recipe that needs no more components.
auto make_paused_craft(const recipe_id& id) -> detached_ptr<item> {
    auto craft =
        item::spawn(&id.obj(), 1, std::vector<detached_ptr<item>>{}, std::vector<item_comp>{});
    craft->set_tools_to_continue(true);
    return craft;
}

} // namespace

/// Checks that a paused craft needs its tool qualities to continue. A player could start a craft,
/// pause it, drop the tools and continue the craft without them. The `test_rock_screw_quality`
/// recipe needs SCREW 1. The test continues a paused craft with no tools and expects a refusal,
/// then with `test_screwdriver` and expects success.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10704
TEST_CASE(
    "refuses to continue a paused craft without its tool qualities", "[crafting][craft_continue]") {
    clear_all_state();
    auto& you = get_avatar();
    auto craft = make_paused_craft(recipe_id("test_rock_screw_quality"));

    CHECK_FALSE(you.can_continue_craft(*craft));

    you.i_add(item::spawn("test_screwdriver"));
    you.invalidate_crafting_inventory();
    CHECK(you.can_continue_craft(*craft));
}
