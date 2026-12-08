#include "../src/map/map.h"
#include "../src/vehicle/vehicle_part.h"
#include "avatar.h"
#include "avatar_action.h"
#include "ballistics.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "dispersion.h"
#include "game.h"
#include "item.h"
#include "map_helpers.h"
#include "monster.h"
#include "npc.h"
#include "options_helpers.h"
#include "player.h"
#include "player_helpers.h"
#include "projectile.h"
#include "ranged.h"
#include "state_helpers.h"
#include "vehicle/vehicle.h"

#include <algorithm>
#include <array>
#include <list>
#include <memory>
#include <ostream>
#include <ranges>
#include <string>
#include <vector>

static auto shooter_pos_abs() -> tripoint_abs_ms { return test_origin; }

static auto shooter_pos_bub() -> tripoint_bub_ms { return abs_to_bub(shooter_pos_abs()); }

static auto update_player_visibility_cache() -> void {
    const auto pos = shooter_pos_bub();
    g->m.invalidate_map_cache(pos.z());
    g->m.build_map_cache(pos.z());
    g->m.update_visibility_cache(pos.z());
}

static auto set_up_player_vision() -> void {
    g->u.setpos(shooter_pos_abs());
    g->u.worn.clear();
    g->reset_light_level();

    REQUIRE(!g->u.is_blind());
    REQUIRE(!g->u.in_sleep_state());

    g->u.recalc_sight_limits();

    calendar::turn = calendar::turn_zero + 12_hours;

    update_player_visibility_cache();
    update_player_visibility_cache();
}

TEST_CASE("Aiming at a clearly visible target", "[ranged][aiming]") {
    clear_all_state();
    set_up_player_vision();
    player& shooter = g->u;
    arm_character(shooter, "glock_19");
    int max_range = shooter.primary_weapon().gun_range(&shooter);
    REQUIRE(max_range >= 10);
    REQUIRE(max_range < 30);

    WHEN("The target is within range") {
        monster& z = spawn_test_monster("debug_mon", shooter_pos_bub() + point(5, 0));
        THEN("The target is in targetable creatures") {
            std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
            CHECK(std::count(t.begin(), t.end(), &z) > 0);
        }
    }

    WHEN("The target is outside range") {
        monster& z = spawn_test_monster("debug_mon", shooter_pos_bub() + point(30, 0));
        THEN("The target is not in targetable creatures") {
            std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
            CHECK(std::count(t.begin(), t.end(), &z) == 0);
        }
    }

    WHEN("Multiple targets are within range") {
        constexpr int num_creatures = 5;
        for (int x = 0; x < num_creatures; x++) {
            spawn_test_monster("debug_mon", shooter_pos_bub() + point(5 + x, 0));
        }
        THEN("All are targetable") {
            std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
            CHECK(t.size() == num_creatures);
        }
    }

    WHEN("One target is within range, one is outside it") {
        monster& z1 = spawn_test_monster("debug_mon", shooter_pos_bub() + point(5, 0));
        monster& z2 = spawn_test_monster("debug_mon", shooter_pos_bub() + point(30, 0));
        THEN("Only the target within range is targetable") {
            std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
            CHECK(t.size() == 1);
            CHECK(std::count(t.begin(), t.end(), &z1) == 1);
            CHECK(std::count(t.begin(), t.end(), &z2) == 0);
        }
    }
}

TEST_CASE(
    "Projectile damage message visibility survives dirty target-ui cache",
    "[ranged][aiming][issue-9669]") {
#if defined(CATA_SDL)
    clear_all_state();
    set_up_player_vision();
    const auto no_projectile_animation = override_option("ANIMATION_PROJECTILES", "false");
    auto& shooter = g->u;
    arm_character(shooter, "glock_19");

    auto& here = get_map();
    const auto shooter_pos = shooter_pos_bub();
    const auto target_pos = shooter_pos + point(5, 0);
    for (const auto x : std::views::iota(0, 6)) {
        const auto pos = shooter_pos + point(x, 0);
        here.ter_set(pos, ter_id("t_dirt"));
        here.furn_set(pos, furn_id("f_null"));
    }

    auto& z = spawn_test_monster("debug_mon", target_pos);
    update_player_visibility_cache();
    const auto starting_hp = z.get_hp();
    REQUIRE(shooter.sees(z));

    here.invalidate_map_cache(shooter_pos.z());
    REQUIRE(here.visibility_caches_dirty());

    auto test_proj = projectile{};
    auto& gun = shooter.primary_weapon();
    test_proj.speed = gun.gun_speed();
    test_proj.range = gun.gun_range();
    test_proj.impact = gun.gun_damage();
    const auto attack =
        projectile_attack(test_proj, shooter_pos, target_pos, dispersion_sources{}, &shooter, &gun);

    REQUIRE(attack.hit_critter == &z);
    REQUIRE(z.get_hp() < starting_hp);
    CHECK(shooter.sees(z));
#endif // CATA_SDL
}

TEST_CASE("Aiming at a loaded target on another z-level", "[ranged][aiming][zlevel]") {
    clear_all_state();

    const auto shooter_abs = shooter_pos_abs();
    g->u.setpos(shooter_abs);
    const auto shooter_pos = abs_to_bub(shooter_abs);
    auto& shooter = g->u;
    clear_character(shooter, true);
    shooter.add_effect(efftype_id("debug_clairvoyance"), 1_seconds);
    shooter.recalc_sight_limits();
    arm_character(shooter, "glock_19");

    auto& here = get_map();
    // Both targets are visible through open air: 1 z-level up, and on a roof 2 z-levels up.
    const auto on_roof = GENERATE(false, true);
    const auto target_pos = shooter_pos + (on_roof ? tripoint(4, 0, 2) : tripoint_above);
    here.ter_set(shooter_pos, ter_id("t_dirt"));
    here.furn_set(shooter_pos, furn_id("f_null"));
    here.ter_set(target_pos, ter_id(on_roof ? "t_strong_roof" : "t_open_air"));
    here.furn_set(target_pos, furn_id("f_null"));

    auto& z = spawn_test_monster("debug_mon", target_pos);
    REQUIRE(shooter.sees(z));

    const auto max_range = shooter.primary_weapon().gun_range(&shooter);
    REQUIRE(max_range >= 10);

    const auto targets = ranged::targetable_creatures(shooter, max_range);
    CHECK(std::count(targets.begin(), targets.end(), &z) == 1);

    // With a floor at z-level 1 over the line, neither target is listed.
    for (const auto x : std::views::iota(0, 4)) {
        here.ter_set(shooter_pos + tripoint(x, 0, 1), ter_id("t_strong_floor"));
    }
    CHECK(std::ranges::count(ranged::targetable_creatures(shooter, max_range), &z) == 0);
}

TEST_CASE("Aiming at a target behind wall", "[ranged][aiming]") {
    clear_all_state();
    player& shooter = g->u;
    clear_character(shooter, true);
    shooter.add_effect(efftype_id("debug_clairvoyance"), 1_seconds);
    arm_character(shooter, "glock_19");
    int max_range = shooter.primary_weapon().gun_range(&shooter);
    REQUIRE(max_range >= 5);
    for (int y_off = -1; y_off <= 1; y_off++) {
        g->m.ter_set(shooter_pos_bub() + point(1, y_off), t_wall);
    }

    set_up_player_vision();
    monster& z = spawn_test_monster("debug_mon", shooter_pos_bub() + point(2, 0));
    WHEN("There is no direct, passable line to target") {
        const auto path = g->m.find_clear_path(shooter.bub_pos(), z.bub_pos());
        int impassable_tiles =
            std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
                return g->m.impassable(p);
            });
        REQUIRE(impassable_tiles >= 1);
        AND_WHEN("All the tiles on the most direct line are opaque") {
            int non_transparent_tiles =
                std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
                    return !g->m.is_transparent(p);
                });
            REQUIRE(non_transparent_tiles > 0);
            AND_WHEN("The shooter sees the target due to a non-vision effect") {

                REQUIRE(shooter.sees(z));
                THEN("The target is not in targetable creatures") {
                    std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
                    CHECK(std::count(t.begin(), t.end(), &z) == 0);
                }
            }
        }
    }
}

TEST_CASE("Aiming at a target behind bars", "[ranged][aiming]") {
    clear_all_state();
    set_up_player_vision();
    player& shooter = g->u;
    arm_character(shooter, "glock_19");
    int max_range = shooter.primary_weapon().gun_range(&shooter);
    REQUIRE(max_range >= 5);
    for (int y_off = -1; y_off <= 1; y_off++) {
        g->m.ter_set(shooter_pos_bub() + point(1, y_off), t_window_bars);
    }
    monster& z = spawn_test_monster("debug_mon", shooter_pos_bub() + point(2, 0));
    update_player_visibility_cache();
    WHEN("There is no direct, passable line to target") {
        const auto path = g->m.find_clear_path(shooter.bub_pos(), z.bub_pos());
        int impassable_tiles =
            std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
                return g->m.impassable(p);
            });
        REQUIRE(impassable_tiles >= 1);
        // Transparent and NOT hardcoded to absorb bullets (t_window etc.)
        AND_WHEN("All the tiles on the most direct line are transparent") {
            int non_transparent_tiles =
                std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
                    return !g->m.is_transparent(p);
                });
            REQUIRE(non_transparent_tiles == 0);
            THEN("The target is in targetable creatures") {
                std::vector<Creature*> t = ranged::targetable_creatures(shooter, max_range);
                CHECK(std::count(t.begin(), t.end(), &z) > 0);
            }
        }
    }
}

TEST_CASE("Aiming a turret from a solid vehicle", "[ranged][aiming]") {
    clear_all_state();
    set_up_player_vision();
    avatar& shooter = g->u;
    shooter.setpos(shooter_pos_abs());
    arm_character(shooter, "glock_19");
    int max_range = shooter.primary_weapon().gun_range(&shooter);
    REQUIRE(max_range >= 5);

    monster& z = spawn_test_monster("debug_mon", shooter_pos_bub() + point(5, 0));

    const auto path = g->m.find_clear_path(shooter.bub_pos(), z.bub_pos());
    int impassable_tiles_before =
        std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
            return g->m.impassable(p);
        });
    REQUIRE(impassable_tiles_before == 0);

    vehicle* veh =
        g->m.add_vehicle(vproto_id("turret_test"), shooter_pos_bub(), 0_degrees, 100, 0, false);
    REQUIRE(veh != nullptr);
    update_player_visibility_cache();

    WHEN("Shooter's line of fire becomes blocked by vehicle's windshield") {
        int impassable_tiles_after =
            std::count_if(path.begin(), path.end(), [](const tripoint_bub_ms& p) {
                return g->m.impassable(p);
            });
        REQUIRE(impassable_tiles_after >= 1);
        REQUIRE(shooter.sees(z));
        AND_WHEN("All the blocking tiles are impassable only because of the vehicle") {
            int non_vehicle_blocking_tiles =
                std::count_if(path.begin(), path.end(), [&veh](const tripoint_bub_ms& p) {
                    return g->m.move_cost(p, veh) == 0;
                });
            REQUIRE(non_vehicle_blocking_tiles == 0);
            AND_WHEN("The shooter aims the turret") {
                turret_data turret = veh->turret_query(shooter_pos_abs());
                REQUIRE(static_cast<bool>(turret));
                REQUIRE(turret.query() == turret_data::status::ready);
                REQUIRE(avatar_action::can_fire_turret(shooter, g->m, turret));
                THEN("The list of targets inclues the target") {
                    std::vector<Creature*> t =
                        ranged::targetable_creatures(shooter, max_range, turret);
                    CHECK(std::count(t.begin(), t.end(), &z) > 0);
                }
            }
        }
    }
}

// either the test is broken or it's a false positive
// https://github.com/catchorg/Catch2/blob/4e8d92bf02f7d1c8006a0e7a5ecabd8e62d98502/docs/skipping-passing-failing.md
// our Catch2 version is too old for SKIP() directive
//
// TEST_CASE( "Aiming at a target partially covered by a wall",
// "[.][ranged][aiming][slow][!mayfail]" )
// {
//     clear_all_state();
//     standard_npc shooter( "Shooter", shooter_pos, {}, 0, 8, 8, 8, 8 );
//     arm_character( shooter, "win70" );
//     int max_range = shooter.primary_weapon().gun_range( &shooter );
//     REQUIRE( max_range >= 55 );

//     int unseen = 0;
//     std::vector<std::pair<tripoint, tripoint>> failed;

//     for( int rot = 0; rot < 4; rot++ ) {
//         for( int x = 5; x < 30; x++ ) {
//             for( int y = 5; y < 30; y++ ) {
//                 point wall_offset = point( x, y ).rotate( rot, point_zero );
//                 const tripoint_bub_ms wall_pos = shooter_pos + wall_offset;
//                 g->m.ter_set( wall_pos, t_wall );
//                 point mon_offset = point( x, y + 1 ).rotate( rot, point_zero );
//                 const tripoint_bub_ms monster_pos = shooter_pos + mon_offset;
//                 monster &z = spawn_test_monster( "debug_mon", monster_pos );
//                 if( !shooter.sees( z ) ) {
//                     // TODO: Use player for this, so that this isn't needed
//                     unseen++;
//                     continue;
//                 }
//                 const auto path = g->m.find_clear_path( shooter.bub_pos(), z.bub_pos() );
//                 std::vector<Creature *> t = ranged::targetable_creatures( shooter, max_range );
//                 if( std::count( t.begin(), t.end(), &z ) == 0 ) {
//                     failed.emplace_back( wall_pos, monster_pos );
//                 }

//                 g->m.ter_set( wall_pos, t_dirt );
//                 clear_creatures();
//             }
//         }
//     }

//     CAPTURE( unseen );
//     CAPTURE( failed );
//     CHECK( failed.empty() );
//     CHECK( unseen == 0 );
// }

/// Checks which loaded guns a character with the "Gun Shy" trait can fire.
/// A Gun Shy character must refuse firearms and must fire pneumatic guns.
/// Call avatar_action::can_fire_weapon, as the fire command does, with each loaded gun.
/// For the firearm "test_shotgun", expect false.
/// For the pneumatic gun "test_pneumatic_shotgun", expect true.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/9581
TEST_CASE("gun_shy_character_fires_pneumatic_guns", "[ranged][trait]") {
    clear_all_state();
    auto& you = get_avatar();
    you.set_mutation(trait_id("GUNSHY"));
    const auto loaded = [](const char* id) -> item& {
        auto& gun = *item::spawn_temporary(itype_id(id));
        gun.ammo_set(gun.ammo_default());
        return gun;
    };
    CHECK_FALSE(avatar_action::can_fire_weapon(you, get_map(), loaded("test_shotgun")));
    CHECK(avatar_action::can_fire_weapon(you, get_map(), loaded("test_pneumatic_shotgun")));
}
