#include "../src/map/map.h"
#include "activity_skip_wait_helpers.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "game/game.h"
#include "sdl/sounds.h"

/// Checks that a skip window drops the sounds of each tick, as a normal turn does. If the window
/// keeps old sounds, monsters hear them again in each tick and the wait gets slower.
/// Before a 10 minute wait, the test makes a monster sound "moo", which goes to the batch flood
/// fill queue, and a sound "slam", which is flood filled at once. After the wait and a batch flood
/// fill of the queue, at most one sound per monster must remain: a footstep from the last tick.
/// The town scene has 12 cows, the field scene has none. The player must still hear sounds in the
/// window: after a "crash" inside a town house, the player gets a sound marker behind the wall.
TEST_CASE("drops the sounds of each tick in skip windows", "[activity][fixed_window][sound]") {
    const auto scene = GENERATE(wait_scene::field, wait_scene::town);
    CAPTURE(static_cast<int>(scene));
    const auto skip_options = skip_window_options{};
    const auto action_scale = override_option("TIME_ACTION_SCALE", "100");
    setup_wait_scene(scene);
    hold_weather(weather_type_id("clear"), 18_c);
    auto& here = get_map();
    const auto origin = g->u.bub_pos() + point(5, 0);
    sounds::sound({.volume = 70, .origin = origin, .description = "moo", .from_monster = true});
    sounds::sound({.volume = 70, .origin = origin, .description = "slam"});
    sounds::reset_markers();
    sounds::sound({.volume = 100, .origin = tripoint_bub_ms(35, 58, 0), .description = "crash"});

    const auto state = wait_through_activity(10_minutes);
    INFO(state.error_or(""));
    REQUIRE(state.has_value());
    here.batch_flood_fill_sounds();
    CHECK(here.m_sound_cache.sound_instances.size() <= g->num_creatures() - 1);
    if (scene == wait_scene::town) { CHECK_FALSE(sounds::get_footstep_markers().empty()); }
}
