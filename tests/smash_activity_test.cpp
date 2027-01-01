#include "../src/map/map.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "map_helpers.h"
#include "options_helpers.h"
#include "player_activity.h"
#include "player_helpers.h"
#include "smash/smash.h"
#include "smash/smash_activity_actor.h"

namespace {

const auto target = tripoint_bub_ms(61, 60, 0);

/// Unarmed avatar with strength 20 next to `test_f_smash` (destroyed by strength 10 to 30).
auto setup_smash() -> avatar& {
    clear_map();
    clear_avatar();
    auto& you = get_avatar();
    you.setpos(tripoint_bub_ms(60, 60, 0));
    you.str_cur = you.str_max = 20;
    get_map().furn_set(target, furn_str_id("test_f_smash"));
    return you;
}

/// `setup_smash`, then a smash activity that answers the low stamina menu with @p choice.
auto start_smash(const smash_low_stamina_choice choice) -> avatar& {
    auto& you = setup_smash();
    auto actor = std::make_unique<smash_activity_actor>(bub_to_abs(target));
    actor->preset_choice = choice;
    you.assign_activity(std::make_unique<player_activity>(std::move(actor)));
    return you;
}

} // namespace

/// Checks when smash offers to repeat: only when more hits can destroy the target (blocked
/// doors need more strength) and only with the `SMASH_UNTIL_DESTROYED` option on.
TEST_CASE("smash_offers_repeat_only_when_destroyable", "[smash]") {
    setup_smash();
    const auto& here = get_map();
    const auto damaged = smash::hit_result{.did_bash = true};
    CHECK_FALSE(smash::can_destroy(here, target, 9));
    CHECK(smash::can_destroy(here, target, 10));
    get_map().furn_set(target + tripoint_east, furn_str_id("f_door_block_test"));
    CHECK_FALSE(smash::can_destroy(here, target, 39));
    {
        const auto option = override_option("SMASH_UNTIL_DESTROYED", "true");
        CHECK(smash::should_offer_repeat(here, target, false, damaged, 40));
    }
    const auto option = override_option("SMASH_UNTIL_DESTROYED", "false");
    CHECK_FALSE(smash::should_offer_repeat(here, target, false, damaged, 40));
}

/// Checks the main path: the activity keeps hitting until the furniture is gone, then ends.
TEST_CASE("smash_activity_smashes_until_destroyed", "[smash][activity]") {
    auto& you = start_smash(smash_low_stamina_choice::keep_smashing);
    for (auto turn = 0; turn < 500 && *you.activity; ++turn) {
        you.moves += you.get_speed();
        while (you.moves > 0 && *you.activity) { you.activity->do_turn(you); }
    }
    CHECK_FALSE(*you.activity);
    CHECK(get_map().furn(target) == furn_str_id::NULL_ID());
}

/// Checks the low stamina answers: stop ends at once; rest waits, resumes, and stops if
/// stamina is still low after the rest.
TEST_CASE("smash_activity_low_stamina_choices", "[smash][activity]") {
    SECTION("stop") {
        auto& you = start_smash(smash_low_stamina_choice::stop);
        you.set_stamina(0);
        you.activity->do_turn(you);
        CHECK_FALSE(*you.activity);
    }
    SECTION("rest") {
        auto& you = start_smash(smash_low_stamina_choice::rest);
        you.set_stamina(0);
        you.activity->do_turn(you);
        REQUIRE(you.activity->id() == activity_id("ACT_WAIT_STAMINA"));
        you.set_stamina(you.get_stamina_max());
        you.activity->do_turn(you);
        REQUIRE(you.activity->id() == activity_id("ACT_SMASH"));
        you.set_stamina(0);
        you.activity->do_turn(you);
        CHECK_FALSE(*you.activity);
    }
    CHECK(get_map().furn(target) == furn_str_id("test_f_smash"));
}
