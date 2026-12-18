#include "../src/map/map.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "json.h"
#include "map_helpers.h"
#include "options_helpers.h"
#include "player_activity.h"
#include "player_helpers.h"
#include "smash/smash.h"
#include "smash/smash_activity_actor.h"
#include "type_id.h"

#include <memory>
#include <sstream>

namespace {

const activity_id ACT_SMASH("ACT_SMASH");
const activity_id ACT_WAIT_STAMINA("ACT_WAIT_STAMINA");
const furn_str_id furn_test_f_smash("test_f_smash");
const furn_str_id furn_f_door_block_test("f_door_block_test");

const auto avatar_pos = tripoint_bub_ms(60, 60, 0);
const auto target_pos = tripoint_bub_ms(61, 60, 0);

/// Empty map, unarmed avatar at `avatar_pos` with @p strength, and `test_f_smash` east of it.
auto setup_smash(const int strength) -> avatar& {
    clear_map();
    clear_avatar();
    auto& you = get_avatar();
    you.setpos(avatar_pos);
    you.str_max = strength;
    you.str_cur = strength;
    you.set_stamina(you.get_stamina_max());
    get_map().furn_set(target_pos, furn_test_f_smash);
    REQUIRE(smash::smash_strength(you) == strength);
    REQUIRE(get_map().furn(target_pos) == furn_test_f_smash);
    return you;
}

/// Start a smash activity on `target_pos`. @p choice answers the low stamina question.
auto start_smash(avatar& you, const smash_low_stamina_choice choice) -> void {
    auto actor = std::make_unique<smash_activity_actor>(bub_to_abs(target_pos));
    actor->preset_choice = choice;
    you.assign_activity(std::make_unique<player_activity>(std::move(actor)));
    REQUIRE(you.activity->id() == ACT_SMASH);
}

/// Run game turns like `game::process_activity` until the activity ends or @p max_turns pass.
auto run_turns(avatar& you, const int max_turns) -> int {
    auto turns = 0;
    for (; turns < max_turns && *you.activity; ++turns) {
        you.moves += you.get_speed();
        while (you.moves > 0 && *you.activity) { you.activity->do_turn(you); }
    }
    return turns;
}

} // namespace

/// Checks which strength can destroy furniture with more hits. `test_f_smash` breaks with
/// strength 10 to 30, or 40 to 60 when a `BLOCKSDOOR` furniture is next to it. The smash
/// prompt and activity use this check, so a wrong range offers smashing that never ends.
TEST_CASE("smash_can_destroy_uses_the_effective_strength_range", "[smash]") {
    setup_smash(10);
    const auto& here = get_map();

    CHECK_FALSE(smash::can_destroy(here, target_pos, 9));
    CHECK(smash::can_destroy(here, target_pos, 10));

    get_map().furn_set(target_pos + tripoint_east, furn_f_door_block_test);
    CHECK_FALSE(smash::can_destroy(here, target_pos, 39));
    CHECK(smash::can_destroy(here, target_pos, 40));

    get_map().furn_set(target_pos, furn_str_id::NULL_ID());
    get_map().ter_set(target_pos, ter_str_id("t_open_air"));
    REQUIRE(here.ter(target_pos).obj().bash.str_max == -1);
    CHECK_FALSE(smash::can_destroy(here, target_pos, 1000));
}

/// Checks when the smash command asks to keep smashing: only after a hit that damaged
/// furniture or terrain without destroying it, when more hits can destroy it, and only when
/// the `SMASH_UNTIL_DESTROYED` option is on. With the option off, smash hits once as before.
TEST_CASE("smash_offers_to_repeat_only_when_more_hits_can_destroy", "[smash]") {
    setup_smash(20);
    const auto& here = get_map();
    const auto damaged = smash::hit_result{.did_bash = true, .destroyed = false, .stop = false};

    SECTION("option on") {
        const auto option = override_option("SMASH_UNTIL_DESTROYED", "true");
        CHECK(smash::should_offer_repeat(here, target_pos, false, damaged, 20));
        CHECK_FALSE(smash::should_offer_repeat(here, target_pos, false, damaged, 5));
        CHECK_FALSE(smash::should_offer_repeat(here, target_pos, true, damaged, 20));
        CHECK_FALSE(smash::should_offer_repeat(
            here, target_pos, false, {.did_bash = true, .destroyed = true, .stop = false}, 20));
        CHECK_FALSE(smash::should_offer_repeat(
            here, target_pos, false, {.did_bash = true, .destroyed = false, .stop = true}, 20));
        CHECK_FALSE(smash::should_offer_repeat(here, target_pos, false, {}, 20));
    }
    SECTION("option off") {
        const auto option = override_option("SMASH_UNTIL_DESTROYED", "false");
        CHECK_FALSE(smash::should_offer_repeat(here, target_pos, false, damaged, 20));
    }
}

/// Checks the main path: the activity hits once per action until the furniture is destroyed,
/// then ends by itself. Strength 20 destroys `test_f_smash` with half of the hits.
TEST_CASE("smash_activity_smashes_until_destroyed", "[smash][activity]") {
    auto& you = setup_smash(20);
    start_smash(you, smash_low_stamina_choice::keep_smashing);

    run_turns(you, 500);

    CHECK_FALSE(*you.activity);
    CHECK(get_map().furn(target_pos) == furn_str_id::NULL_ID());
}

/// Checks that the activity does not hit when more hits cannot destroy the target.
TEST_CASE("smash_activity_stops_when_target_cannot_be_destroyed", "[smash][activity]") {
    auto& you = setup_smash(5);
    start_smash(you, smash_low_stamina_choice::keep_smashing);
    you.moves = 100;

    you.activity->do_turn(you);

    CHECK_FALSE(*you.activity);
    CHECK(you.moves == 100);
    CHECK(get_map().furn(target_pos) == furn_test_f_smash);
}

/// Checks each answer to the low stamina question. The menu is replaced by `preset_choice`,
/// because a menu needs a player. Stamina 0 is below the low stamina limit (a third of max).
TEST_CASE("smash_activity_low_stamina_choices", "[smash][activity]") {
    auto& you = setup_smash(20);

    SECTION("stop ends the activity without a hit") {
        start_smash(you, smash_low_stamina_choice::stop);
        you.set_stamina(0);
        you.moves = 100;
        you.activity->do_turn(you);

        CHECK_FALSE(*you.activity);
        CHECK(you.moves == 100);
        CHECK(get_map().furn(target_pos) == furn_test_f_smash);
    }
    SECTION("keep smashing hits without a rest") {
        start_smash(you, smash_low_stamina_choice::keep_smashing);
        you.set_stamina(0);
        you.moves = 100;
        you.activity->do_turn(you);

        CHECK(you.moves < 100);
    }
    SECTION("rest waits for stamina, then smashing resumes") {
        start_smash(you, smash_low_stamina_choice::rest);
        you.set_stamina(0);
        you.moves = 100;
        you.activity->do_turn(you);

        REQUIRE(you.activity->id() == ACT_WAIT_STAMINA);
        REQUIRE_FALSE(you.backlog.empty());
        CHECK(you.backlog.front()->id() == ACT_SMASH);
        CHECK(you.backlog.front()->auto_resume);
        CHECK(you.moves == 100);

        you.set_stamina(you.get_stamina_max());
        you.activity->do_turn(you);
        REQUIRE(you.activity->id() == ACT_SMASH);

        AND_THEN("stamina still low after the rest stops smashing") {
            you.set_stamina(0);
            you.moves = 100;
            you.activity->do_turn(you);

            CHECK_FALSE(*you.activity);
            CHECK(you.moves == 100);
        }
    }
}

/// Checks that a saved smash activity keeps its target and the low stamina answer.
/// Without that, a loaded game would ask again or smash a different tile.
TEST_CASE("smash_activity_save_round_trip", "[smash][activity]") {
    auto& you = setup_smash(20);
    you.set_stamina(0);
    auto actor = smash_activity_actor(bub_to_abs(target_pos));
    actor.preset_choice = smash_low_stamina_choice::stop;
    auto act = player_activity();
    actor.do_turn(act, you);

    auto output = std::ostringstream{};
    auto writer = JsonOut(output);
    actor.serialize(writer);
    REQUIRE(output.str().find("\"stamina_choice\":3") != std::string::npos);

    auto input = std::istringstream(output.str());
    auto parser = JsonIn(input);
    const auto loaded = smash_activity_actor::deserialize(parser);
    auto reloaded = std::ostringstream{};
    auto rewriter = JsonOut(reloaded);
    loaded->serialize(rewriter);
    CHECK(reloaded.str() == output.str());
}
