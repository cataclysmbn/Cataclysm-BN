#include "catch/catch.hpp"
#include "item.h"
#include "state_helpers.h"

namespace {

auto spawn_lit_glowstick() -> detached_ptr<item> {
    auto stick = item::spawn("test_glowstick_lit");
    stick->activate();
    return stick;
}

auto process_turns(detached_ptr<item>&& stick, const int turns, const int ticks)
    -> detached_ptr<item> {
    for (auto done = 0; done < turns && stick; done += ticks) {
        stick = item::process(std::move(stick), nullptr, tripoint_bub_ms::zero(), false, ticks);
    }
    return std::move(stick);
}

} // namespace

/// The game processes items in batches of many turns while the player waits or sleeps.
/// Check that a glowstick with `turns_per_charge` 30 uses the same charges over 3000 turns
/// in batches of 60 or 300 turns as it does turn by turn.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/11271
TEST_CASE("uses_same_tool_charges_for_batched_and_single_turns", "[item][tool]") {
    clear_all_state();
    const auto ticks = GENERATE(60, 300);
    CAPTURE(ticks);
    auto per_turn = process_turns(spawn_lit_glowstick(), 3000, 1);
    auto batched = process_turns(spawn_lit_glowstick(), 3000, ticks);
    REQUIRE(per_turn);
    REQUIRE(batched);
    // The glowstick uses a charge on turns 31, 61, ..., so 3000 turns use 99 charges.
    CHECK(per_turn->ammo_remaining() == 1400 - 99);
    CHECK(batched->ammo_remaining() == per_turn->ammo_remaining());
}

/// Check that turning off one glowstick does not reset the turn count of another glowstick.
/// Process one glowstick for 29 turns, turn the other off and on, and repeat 100 times.
TEST_CASE("keeps_tool_turn_count_when_another_tool_turns_off", "[item][tool]") {
    clear_all_state();
    auto stick = spawn_lit_glowstick();
    auto other = spawn_lit_glowstick();
    for (auto i = 0; i < 100; i++) {
        stick = process_turns(std::move(stick), 29, 1);
        REQUIRE(stick);
        other->deactivate();
        other->activate();
    }
    // The glowstick uses a charge on turns 31, 61, ..., so 2900 turns use 96 charges.
    CHECK(stick->ammo_remaining() == 1400 - 96);
}
