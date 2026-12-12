#include "../src/map/map.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "fungal_effects.h"
#include "game.h"
#include "item.h"
#include "map_helpers.h"
#include "mondeath.h"
#include "monster.h"
#include "state_helpers.h"
#include "type_id.h"
#include "vehicle/vehicle.h"

#include <memory>

namespace {

const auto effect_downed = efftype_id("downed");

/// Clears the game state and boards the avatar on a one-tile vehicle seat at (60, 60, 0), sealed
/// with @p seal when @p sealed is true. Returns the seat position.
auto board_seat(const vpart_id& seal, const bool sealed) -> tripoint_bub_ms {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    auto* const veh = here.add_vehicle(vproto_id("none"), pos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("seat"), true) >= 0);
    if (sealed) { REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), seal, true) >= 0); }
    here.add_vehicle_to_cache(veh);
    here.build_map_cache(pos.z(), true);
    you.setpos(pos);
    here.board_vehicle(pos, &you);
    REQUIRE(you.in_vehicle);
    return pos;
}

} // namespace

TEST_CASE("creature_in_field", "[monster],[field]") {
    clear_all_state();
    static const tripoint_bub_ms target_location{5, 5, 0};
    map& here = get_map();
    GIVEN("An acid field") {
        here.add_field(target_location, field_type_id("fd_acid"));
        WHEN("a monster stands on it") {
            monster& test_monster = spawn_test_monster("mon_zombie", target_location);
            REQUIRE(test_monster.get_hp() == test_monster.get_hp_max());
            THEN("the monster takes damage") {
                here.creature_in_field(test_monster);
                CHECK(test_monster.get_hp() < test_monster.get_hp_max());
            }
        }
        WHEN("A monster in a vehicle stands in it") {
            here.add_vehicle(vproto_id("handjack"), target_location, 0_degrees);
            monster& test_monster = spawn_test_monster("mon_zombie", target_location);
            REQUIRE(test_monster.get_hp() == test_monster.get_hp_max());
            THEN("the monster doesn't take damage") {
                here.creature_in_field(test_monster);
                CHECK(test_monster.get_hp() == test_monster.get_hp_max());
            }
        }
    }
}

TEST_CASE("noslip clothing prevents field-based slipping", "[avatar],[field]") {
    clear_all_state();

    auto& here = get_map();
    auto& you = get_avatar();
    const auto field_test_fd_slip = field_type_id("test_fd_slip");
    you.setpos(tripoint_bub_ms(5, 5, 0));
    // Moving the avatar recenters the map, so read its local position afterward.
    const auto target_location = you.bub_pos();

    SECTION("slippery fields down the avatar without noslip footwear") {
        REQUIRE(here.add_field(target_location, field_test_fd_slip));

        here.creature_in_field(you, /*movement_only=*/true);

        CHECK(you.has_effect(effect_downed));
    }

    SECTION("noslip footwear blocks the downed effect from slippery fields") {
        REQUIRE_FALSE(you.wear_item(item::spawn("test_noslip_boots"), false));
        REQUIRE(here.add_field(target_location, field_test_fd_slip));

        here.creature_in_field(you, /*movement_only=*/true);

        CHECK_FALSE(you.has_effect(effect_downed));
    }

    SECTION("noslip enchantments block the downed effect from slippery fields") {
        REQUIRE_FALSE(you.wear_item(item::spawn("test_socks_of_noslip"), false));
        REQUIRE(here.add_field(target_location, field_test_fd_slip));

        here.creature_in_field(you, /*movement_only=*/true);

        CHECK_FALSE(you.has_effect(effect_downed));
    }
}

TEST_CASE("waiting in slippery fields does not knock characters down", "[avatar],[field]") {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    you.setpos(tripoint_bub_ms(5, 5, 0));
    const auto origin = you.abs_pos();
    const auto destination = origin + tripoint_rel_ms(1, 0, 0);
    REQUIRE(
        here.add_field(you.bub_pos() + tripoint_rel_ms(1, 0, 0), field_type_id("test_fd_slip")));
    CHECK_FALSE(you.has_effect(effect_downed));

    g->place_player(abs_to_bub(destination));
    REQUIRE(you.has_effect(effect_downed));
    you.remove_effect(effect_downed);

    for (const auto turn : {1, 2, 3}) {
        INFO("Waiting turn " << turn);
        here.creature_in_field(you);
        CHECK_FALSE(you.has_effect(effect_downed));
    }

    g->place_player(abs_to_bub(origin));
    g->place_player(abs_to_bub(destination));
    CHECK(you.has_effect(effect_downed));
}

/// Checks that an NBC seal keeps fungal spores away from the player in the vehicle.
/// A fungaloid burst calls fungal_effects::fungalize on each tile next to it.
/// Before the fix, the player got spores there in an NBC sealed vehicle, because fungalize had no
/// NOFIELDS check like spore fields have.
/// The test boards a seat with and without an NBC seal and calls fungalize on that tile 20 times.
/// Without the seal, the chance to stay clean is 0.5^20, because the torso alone has a 1 in 2
/// chance per call.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/8494
TEST_CASE("keeps_fungal_spores_out_of_nbc_sealed_vehicles", "[field][vehicle]") {
    const auto sealed = GENERATE(true, false);
    CAPTURE(sealed);
    const auto pos = board_seat(vpart_id("NBC_seal"), sealed);

    for (auto i = 0; i < 20; i++) { fungal_effects(*g, get_map()).fungalize(pos, nullptr, 0.0); }

    CHECK(get_avatar().has_effect(efftype_id("spores")) == !sealed);
}

/// Checks that a boomer bursting next to your NBC-sealed seat does not blind you with bile.
/// Bile fields already stop at an NBC seal, but the death burst puts the boomered effect on
/// adjacent creatures directly. The test boards a seat with and without a seal, spawns a monster
/// next to it and runs the boomer death function on it.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/9869
TEST_CASE("keeps_boomer_bile_out_of_nbc_sealed_vehicles", "[field][vehicle]") {
    const auto sealed = GENERATE(true, false);
    CAPTURE(sealed);
    const auto pos = board_seat(vpart_id("test_NBC_seal"), sealed);

    auto& burster = spawn_test_monster("mon_test_special_attack", pos + tripoint_rel_ms::east());
    // Kill the burster first, as the game does before a death function. mdeath::boomer stumbles
    // live monsters next to it, and it can move a live burster one tile away from the seat.
    burster.set_hp(0);
    mdeath::boomer(burster);

    CHECK(get_avatar().has_effect(efftype_id("boomered")) == !sealed);
}
