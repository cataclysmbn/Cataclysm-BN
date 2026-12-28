#include "../src/map/map.h"
#include "avatar.h"
#include "cata_utility.h"
#include "catalua.h"
#include "catalua/catalua_coord.h"
#include "catalua/catalua_impl.h"
#include "catalua/catalua_sound.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "debug_log_capture.h"
#include "faction.h"
#include "map_helpers.h"
#include "monster.h"
#include "sounds.h"
#include "state_helpers.h"
#include "type_id.h"
#include "weather/weather.h"

#include <algorithm>
#include <string>

namespace {

auto reset_all_sounds() -> void {
    sounds::reset_sounds();
    sounds::clear_floodfill_que(true);
}

/// Makes a noise with `tile_range` = 30 in a wind of `wind` and returns true if a zombie `distance`
/// tiles away reacts.
auto zombie_hears_range_30_from(const int distance, const units::speed wind) -> bool {
    clear_all_state();
    auto& here = get_map();
    auto& weather = get_weather();
    const auto restore_wind = restore_on_out_of_scope<units::speed>(weather.windspeed);
    const auto restore_weather = restore_on_out_of_scope<weather_type_id>(weather.weather_id);
    const auto cleanup = on_out_of_scope([]() {
        reset_all_sounds();
        clear_all_state();
    });
    weather.windspeed = wind;
    weather.weather_id = weather_type_id("clear");

    const auto origin = tripoint_bub_ms(60, 60, 0);
    get_avatar().setpos(tripoint_bub_ms(60, 100, 0));
    auto& zombie = spawn_test_monster("mon_zombie", origin + tripoint(distance, 0, 0));
    here.build_map_cache(0);
    // The overmap terrain below the test map can absorb sound. Make it an open field.
    std::ranges::fill(here.access_cache(0).absorption_cache, SOUND_ABSORPTION_OPEN_FIELD);
    reset_all_sounds();

    auto lua = make_lua_state();
    lua["pos"] = origin;
    lua.safe_script(R"(
        gapi.make_sound({
            pos = pos, tile_range = 30, category = SoundCategory.alarm, description = "a beep"
        })
    )");
    here.batch_flood_fill_sounds();
    sounds::process_sounds();
    return zombie.wandf > 0;
}

} // namespace

/// Checks the conversion from tiles to decibels. A monster hears sounds that are louder than 8 dB
/// below the background noise. On a calm day (35 dB) that is 27 dB, so each result is the lowest
/// volume that is still louder than 27 dB after the loss of the sound flood fill. A 10 m/s wind
/// adds 22 dB to the background noise and to the result. A range of 0 is the tile of the sound,
/// which has no loss, so it must give 28 dB. Underground (25 dB) a limit of the game matters: a
/// sound must be 20 dB on the next tile to go farther than that, so 2 tiles need 27 dB. 191 dB is
/// the maximum of the game, so a huge range must give 191 and not overflow.
TEST_CASE("open_field_volume_for_range_converts_tiles_to_decibels", "[lua][sound]") {
    using cata::detail::open_field_volume_for_range;
    constexpr auto calm = AMBIENT_VOLUME_ABOVEGROUND;
    constexpr auto windy = static_cast<short>(AMBIENT_VOLUME_ABOVEGROUND + 2200);
    constexpr auto underground = AMBIENT_VOLUME_UNDERGROUND;
    CHECK(open_field_volume_for_range(0, calm) == 28);
    CHECK(open_field_volume_for_range(1, calm) == 34);
    CHECK(open_field_volume_for_range(10, calm) == 49);
    CHECK(open_field_volume_for_range(20, calm) == 55);
    CHECK(open_field_volume_for_range(60, calm) == 64);
    CHECK(open_field_volume_for_range(1e300, calm) == 191);
    CHECK(open_field_volume_for_range(30, calm) == 58);
    CHECK(open_field_volume_for_range(30, windy) == 80);
    CHECK(open_field_volume_for_range(30, underground) == 48);
    CHECK(open_field_volume_for_range(0, underground) == 18);
    CHECK(open_field_volume_for_range(1, underground) == 24);
    CHECK(open_field_volume_for_range(2, underground) == 27);
}

/// Checks that `tile_range` means what a mod author expects. A noise with a range of 30 tiles must
/// reach a zombie 30 tiles away, but not a zombie 40 tiles away. The noise goes through the same
/// flood fill and process_sounds() pass as a game turn. A zombie that hears it gets follow turns.
/// A 36 km/h wind drowns out quiet noises, so the noise must be louder to reach the same distance.
TEST_CASE("lua_make_sound_tile_range_reaches_monsters_in_range", "[lua][sound][monster]") {
    const auto wind = GENERATE(units::from_kmh(0), units::from_kmh(36));
    CAPTURE(units::to_kmh(wind));
    CHECK(zombie_hears_range_30_from(30, wind));
    CHECK_FALSE(zombie_hears_range_30_from(40, wind));
}

/// Runs gapi.make_sound with each kind of argument and reads the sounds that reach the map.
/// The script makes 7 noises: 60 dB, 20 tiles, 0 tiles, 500 dB (over the maximum), one from the
/// avatar, one from a zombie, and one with a misspelled key, which only gives a debug message. The
/// 500 dB and zombie noises come last because the game puts loud ambient noises and noises from
/// monsters in a queue. Wrong arguments must give a Lua error that names the key, and make no
/// noise.
TEST_CASE("lua_make_sound_creates_sound_events", "[lua][sound]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() {
        reset_all_sounds();
        clear_all_state();
    });
    auto& here = get_map();
    auto& you = get_avatar();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    you.setpos(tripoint_bub_ms(65, 60, 0));
    auto& zombie = spawn_test_monster("mon_zombie", tripoint_bub_ms(70, 60, 0));
    here.build_map_cache(0);
    reset_all_sounds();

    auto lua = make_lua_state();
    auto test_data = lua.create_table();
    test_data["pos"] = origin;
    test_data["monster"] = &zombie;
    lua.globals()["test_data"] = test_data;
    const auto dmsg = capture_debugmsg_during([&]() {
        run_lua_script(lua, "tests/lua/gapi_make_sound_test.lua");
    });
    CHECK_THAT(dmsg, Catch::Contains("unknown key sorce"));
    here.batch_flood_fill_sounds();

    const auto& instances = here.m_sound_cache.sound_instances;
    REQUIRE(instances.size() == 7);
    const auto& by_volume = instances[0].sound;
    CHECK(by_volume.volume == 60);
    CHECK(by_volume.origin == origin);
    CHECK(by_volume.category == sounds::sound_t::alarm);
    CHECK(by_volume.description == "a beep");
    CHECK(by_volume.id == "misc");
    CHECK(by_volume.variant == "beep");
    CHECK_FALSE(by_volume.movement_noise);
    CHECK_FALSE((by_volume.from_player || by_volume.from_npc || by_volume.from_monster));

    CHECK(instances[1].sound.volume == 55);
    CHECK(instances[1].sound.variant == "default");
    CHECK(instances[2].sound.volume == 28);
    CHECK(instances[5].sound.volume == 191);

    const auto& by_avatar = instances[3].sound;
    CHECK(by_avatar.from_player);
    CHECK(by_avatar.movement_noise);
    CHECK(by_avatar.faction == you.get_faction()->id);
    CHECK(by_avatar.monfaction == you.get_faction()->mon_faction);

    const auto& by_zombie = instances[6].sound;
    CHECK(by_zombie.from_monster);
    CHECK(by_zombie.monfaction == zombie.faction.id());

    const auto check_error = [&](const std::string& key, const std::string& expected) {
        CAPTURE(key);
        CHECK_THAT(test_data.get<std::string>(key), Catch::Contains(expected));
    };
    check_error("error_no_volume", "exactly one of `volume` and `tile_range`");
    check_error("error_both_volumes", "exactly one of `volume` and `tile_range`");
    check_error("error_plain_volume", "`volume` must be a Sound");
    check_error("error_text_range", "`tile_range` must be a number");
    check_error("error_negative_range", "`tile_range` must be 0 or more");
    check_error("error_nan_range", "`tile_range` must be 0 or more");
    check_error("error_no_pos", "`pos` must be a TripointBubMs");
    check_error("error_no_category", "`category` must be a SoundCategory");
    check_error("error_no_description", "`description` must be a non-empty string");
    check_error("error_bad_source", "`source` must be a Creature");
}
