#include "../src/map/map.h"
#include "activity_actor_definitions.h"
#include "activity_handlers.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "character.h"
#include "character_turn.h"
#include "coordinates.h"
#include "enums.h"
#include "flag.h"
#include "game.h"
#include "iexamine.h"
#include "item.h"
#include "itype.h"
#include "iuse_actor.h"
#include "map/field_type.h"
#include "map_helpers.h"
#include "player_activity.h"
#include "player_helpers.h"
#include "rng.h"
#include "state_helpers.h"
#include "trap.h"
#include "type_id.h"
#include "units_angle.h"
#include "units_volume.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "weather/weather.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

static const activity_id ACT_NULL = activity_id::NULL_ID();
static const activity_id ACT_BOLTCUTTING("ACT_BOLTCUTTING");
static const activity_id ACT_HACKSAW("ACT_HACKSAW");
static const activity_id ACT_OXYTORCH("ACT_OXYTORCH");

static const furn_str_id furn_t_test_f_boltcut1("test_f_boltcut1");
static const furn_str_id furn_t_test_f_boltcut2("test_f_boltcut2");
static const furn_str_id furn_t_test_f_boltcut3("test_f_boltcut3");
static const furn_str_id furn_t_test_f_hacksaw1("test_f_hacksaw1");
static const furn_str_id furn_t_test_f_hacksaw2("test_f_hacksaw2");
static const furn_str_id furn_t_test_f_hacksaw3("test_f_hacksaw3");
static const furn_str_id furn_t_test_f_oxytorch1("test_f_oxytorch1");
static const furn_str_id furn_t_test_f_oxytorch2("test_f_oxytorch2");
static const furn_str_id furn_t_test_f_oxytorch3("test_f_oxytorch3");

static const itype_id itype_oxyacetylene("oxyacetylene");
static const itype_id itype_test_boltcutter("test_boltcutter");
static const itype_id itype_test_boltcutter_elec("test_boltcutter_elec");
static const itype_id itype_test_hacksaw("test_hacksaw");
static const itype_id itype_test_hacksaw_elec("test_hacksaw_elec");
static const itype_id itype_test_oxytorch("test_oxytorch");

static const quality_id qual_SAW_M("SAW_M");
static const quality_id qual_WELD("WELD");

static const ter_str_id ter_test_t_oxytorch1("test_t_oxytorch1");
static const ter_str_id ter_test_t_oxytorch2("test_t_oxytorch2");

static const ter_str_id ter_test_t_boltcut1("test_t_boltcut1");
static const ter_str_id ter_test_t_boltcut2("test_t_boltcut2");
static const ter_str_id ter_test_t_hacksaw1("test_t_hacksaw1");
static const ter_str_id ter_test_t_hacksaw2("test_t_hacksaw2");

TEST_CASE(
    "fill_liquid_from_infinite_water_respects_ground_pour_amount", "[activity][fluid_regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    auto& you = get_avatar();
    const auto source = tripoint_bub_ms(60, 60, 0);
    const auto target = tripoint_bub_ms(62, 60, 0);
    const auto water_field = field_type_id("fd_water");
    g->place_player(tripoint_bub_ms(61, 60, 0));
    here.ter_set(source, ter_str_id("t_water_sh"));
    REQUIRE(here.water_from(source));
    const auto charges_per_turn =
        std::max(1, here.water_from(source)->charges_per_volume(units::from_liter(4.0F / 6.0F)));
    const auto requested = charges_per_turn + 1;

    auto activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    activity.values = {LST_INFINITE_MAP, 0, LTT_MAP, requested};
    activity.coords = {bub_to_abs(source), bub_to_abs(target)};

    activity_handlers::fill_liquid_do_turn(&activity, &you);
    CHECK_FALSE(activity.is_null());
    CHECK(activity.values[3] == 1);
    CHECK(here.get_field(target, water_field) != nullptr);

    activity_handlers::fill_liquid_do_turn(&activity, &you);
    CHECK(activity.is_null());

    here.remove_field(target, water_field);
    auto zero_activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    zero_activity.values = {LST_INFINITE_MAP, 0, LTT_MAP, 0};
    zero_activity.coords = {bub_to_abs(source), bub_to_abs(target)};
    activity_handlers::fill_liquid_do_turn(&zero_activity, &you);
    CHECK(zero_activity.is_null());
    CHECK(here.get_field(target, water_field) == nullptr);

    auto legacy_activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    legacy_activity.values = {LST_INFINITE_MAP, 0, LTT_MAP};
    legacy_activity.coords = {bub_to_abs(source), bub_to_abs(target)};
    activity_handlers::fill_liquid_do_turn(&legacy_activity, &you);
    CHECK_FALSE(legacy_activity.is_null());
    CHECK(here.get_field(target, water_field) != nullptr);
}

TEST_CASE(
    "fill_liquid_from_vehicle_respects_ground_pour_amount_and_exhaustion",
    "[activity][fluid_regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    auto& you = get_avatar();
    const auto source = tripoint_bub_ms(60, 60, 0);
    const auto target = tripoint_bub_ms(62, 60, 0);
    const auto water_field = field_type_id("fd_water");
    g->place_player(tripoint_bub_ms(61, 60, 0));
    auto* vehicle = here.add_vehicle(vproto_id("none"), source, 0_degrees, 0, 0);
    REQUIRE(vehicle);
    REQUIRE(vehicle->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    const auto tank_index =
        vehicle->install_part(tripoint_mnt_veh::zero(), vpart_id("tank_small"), true);
    REQUIRE(tank_index >= 0);
    here.add_vehicle_to_cache(vehicle);
    here.build_map_cache(source.z(), true);
    const auto vehicle_source = vehicle->bub_part_location(0);
    REQUIRE(here.veh_at(vehicle_source));
    auto& tank = vehicle->part(tank_index);
    const auto water = itype_id("water_clean");
    REQUIRE(tank.ammo_set(water, 20) > 0);
    const auto initial_charges = tank.ammo_remaining();
    const auto charges_per_turn = std::
        max(1, tank.get_base().contents.back().charges_per_volume(units::from_liter(4.0F / 6.0F)));
    const auto requested = charges_per_turn + 1;

    auto activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    activity.values = {LST_VEHICLE, tank_index, LTT_MAP, requested};
    activity.coords = {bub_to_abs(vehicle_source), bub_to_abs(target)};
    activity_handlers::fill_liquid_do_turn(&activity, &you);
    CHECK_FALSE(activity.is_null());
    CHECK(activity.values[3] == 1);
    CHECK(tank.ammo_remaining() == initial_charges - charges_per_turn);
    CHECK(here.get_field(target, water_field) != nullptr);

    activity_handlers::fill_liquid_do_turn(&activity, &you);
    CHECK(activity.is_null());
    CHECK(tank.ammo_remaining() == initial_charges - requested);

    here.remove_field(target, water_field);
    auto zero_activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    zero_activity.values = {LST_VEHICLE, tank_index, LTT_MAP, 0};
    zero_activity.coords = {bub_to_abs(vehicle_source), bub_to_abs(target)};
    activity_handlers::fill_liquid_do_turn(&zero_activity, &you);
    CHECK(zero_activity.is_null());
    CHECK(tank.ammo_remaining() == initial_charges - requested);
    CHECK(here.get_field(target, water_field) == nullptr);

    REQUIRE(tank.ammo_set(water, 1) > 0);
    auto exhausted_activity = player_activity(activity_id("ACT_FILL_LIQUID"));
    exhausted_activity.values = {LST_VEHICLE, tank_index, LTT_MAP, 3};
    exhausted_activity.coords = {bub_to_abs(vehicle_source), bub_to_abs(target)};
    activity_handlers::fill_liquid_do_turn(&exhausted_activity, &you);
    CHECK(exhausted_activity.is_null());
    CHECK(exhausted_activity.values[3] == 2);
    CHECK(tank.ammo_remaining() == 0);
    CHECK(here.get_field(target, water_field) != nullptr);
}

TEST_CASE("boltcut", "[activity][boltcut]") {
    map& mp = get_map();
    avatar& dummy = get_avatar();

    auto setup_dummy = [&dummy]() -> item& {
        item& cutter = dummy.i_add(item::spawn(itype_test_boltcutter));
        dummy.wield(cutter);

        REQUIRE(dummy.primary_weapon().typeId() == itype_test_boltcutter);

        return cutter;
    };

    auto setup_activity = [&dummy](item& cutter) -> void {
        auto act = std::make_unique<
            boltcutting_activity_actor>(tripoint_bub_ms::zero(), safe_reference<item>(cutter));
        act->testing = true;
        dummy.assign_activity(std::make_unique<player_activity>(std::move(act)));
    };

    SECTION("boltcut start checks") {
        GIVEN("a tripoint_bub_ms with nothing") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_null);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_null);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            THEN("boltcutting activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with invalid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_dirt);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_dirt);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            THEN("boltcutting activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_boltcut1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            THEN("boltcutting activity can start") {
                CHECK(dummy.activity->id() == ACT_BOLTCUTTING);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_boltcut1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            THEN("boltcutting activity can start") {
                CHECK(dummy.activity->id() == ACT_BOLTCUTTING);
            }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_boltcut1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);
            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);

            WHEN("terrain has a duration of 10 seconds") {
                REQUIRE(ter_test_t_boltcut1->boltcut->duration() == 10_seconds);
                THEN("moves_left is equal to 10 seconds") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(10_seconds));
                }
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_boltcut1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);
            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);

            WHEN("furniture has a duration of 5 seconds") {
                REQUIRE(furn_t_test_f_boltcut1->boltcut->duration() == 5_seconds);
                THEN("moves_left is equal to 5 seconds") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(5_seconds));
                }
            }
        }
    }

    SECTION("boltcut turn checks") {
        GIVEN("player is in mid activity") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_boltcut3);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut3);

            item& boltcutter_elec = dummy.i_add(
                item::spawn(itype_test_boltcutter_elec, calendar::start_of_cataclysm, 2));
            dummy.wield(boltcutter_elec);

            REQUIRE(dummy.primary_weapon().typeId() == itype_test_boltcutter_elec);

            setup_activity(boltcutter_elec);
            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);
            process_activity(dummy);

            WHEN("player runs out of charges") {
                REQUIRE(dummy.activity->id() == ACT_NULL);

                THEN("player recharges with fuel") {
                    boltcutter_elec.ammo_set(boltcutter_elec.ammo_default(), -1);

                    AND_THEN("player can resume the activity") {
                        setup_activity(boltcutter_elec);
                        dummy.moves = dummy.get_speed();
                        dummy.activity->do_turn(dummy);
                        CHECK(dummy.activity->id() == ACT_BOLTCUTTING);
                        CHECK(dummy.activity->get_moves_left()
                              < to_moves<int>(furn_t_test_f_boltcut3->boltcut->duration()));
                    }
                }
            }
        }
    }

    SECTION("boltcut finish checks") {
        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_boltcut1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("terrain gets converted to new terrain type") {
                CHECK(mp.ter(tripoint_bub_ms::zero()) == t_dirt);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_boltcut1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut1);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == f_null);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_boltcut2);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut2);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_boltcut1);
            }
        }


        GIVEN("a tripoint_bub_ms with a valid furniture with byproducts") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_boltcut2);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_boltcut2);

            item& boltcutter = setup_dummy();
            setup_activity(boltcutter);

            REQUIRE(ter_test_t_boltcut2->boltcut->byproducts().size() == 2);

            REQUIRE(dummy.activity->id() == ACT_BOLTCUTTING);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            const itype_id test_amount("test_rock");
            const itype_id test_random("test_2x4");

            WHEN("boltcut acitivy finishes") {
                CHECK(dummy.activity->id() == ACT_NULL);

                THEN("player receives the items") {
                    int count_amount = 0;
                    int count_random = 0;
                    for (const auto& it : get_map().i_at(tripoint_bub_ms::zero())) {
                        // can't use switch here
                        const itype_id it_id = it->typeId();
                        if (it_id == test_amount) {
                            count_amount += it->charges;
                        } else if (it_id == test_random) {
                            count_random += 1;
                        }
                    }

                    CHECK(count_amount == 3);
                    CHECK((7 <= count_random && count_random <= 9));
                }
            }
        }
    }
}

TEST_CASE("hacksaw", "[activity][hacksaw]") {
    map& mp = get_map();
    avatar& dummy = get_avatar();

    auto setup_dummy = [&dummy]() -> item& {
        item& saw = dummy.i_add(item::spawn(itype_test_hacksaw));
        dummy.wield(saw);

        REQUIRE(dummy.primary_weapon().typeId() == itype_test_hacksaw);
        REQUIRE(dummy.max_quality(qual_SAW_M) == 10);

        return saw;
    };

    auto setup_activity = [&dummy](item& saw) -> void {
        auto act = std::make_unique<
            hacksaw_activity_actor>(tripoint_bub_ms::zero(), safe_reference<item>(saw));
        act->testing = true;
        dummy.assign_activity(std::make_unique<player_activity>(std::move(act)));
    };

    SECTION("hacksaw start checks") {
        GIVEN("a tripoint_bub_ms with nothing") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_null);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_null);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            THEN("hacksaw activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with invalid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_dirt);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_dirt);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            THEN("hacksaw activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_hacksaw1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            THEN("hacksaw activity can start") { CHECK(dummy.activity->id() == ACT_HACKSAW); }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_hacksaw1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            THEN("hacksaw activity can start") { CHECK(dummy.activity->id() == ACT_HACKSAW); }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_hacksaw1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);
            REQUIRE(dummy.activity->id() == ACT_HACKSAW);

            WHEN("terrain has a duration of 10 minutes") {
                REQUIRE(ter_test_t_hacksaw1->hacksaw->duration() == 10_minutes);
                THEN("moves_left is equal to 10 minutes") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(10_minutes));
                }
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_hacksaw1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);
            REQUIRE(dummy.activity->id() == ACT_HACKSAW);

            WHEN("furniture has a duration of 5 minutes") {
                REQUIRE(furn_t_test_f_hacksaw1->hacksaw->duration() == 5_minutes);
                THEN("moves_left is equal to 5 minutes") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(5_minutes));
                }
            }
        }
    }

    SECTION("hacksaw turn checks") {
        GIVEN("player is in mid activity") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_hacksaw3);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw3);

            item& hacksaw_elec = dummy.i_add(
                item::spawn(itype_test_hacksaw_elec, calendar::start_of_cataclysm, 1));
            dummy.wield(hacksaw_elec);

            REQUIRE(dummy.primary_weapon().typeId() == itype_test_hacksaw_elec);
            REQUIRE(dummy.max_quality(qual_SAW_M) == 10);

            setup_activity(hacksaw_elec);
            REQUIRE(dummy.activity->id() == ACT_HACKSAW);
            process_activity(dummy);

            WHEN("player runs out of charges") {
                REQUIRE(dummy.activity->id() == ACT_NULL);

                THEN("player recharges with fuel") {
                    hacksaw_elec.ammo_set(hacksaw_elec.ammo_default(), -1);

                    AND_THEN("player can resume the activity") {
                        setup_activity(hacksaw_elec);
                        dummy.moves = dummy.get_speed();
                        dummy.activity->do_turn(dummy);
                        CHECK(dummy.activity->id() == ACT_HACKSAW);
                        CHECK(dummy.activity->get_moves_left()
                              < to_moves<int>(furn_t_test_f_hacksaw3->hacksaw->duration()));
                    }
                }
            }
        }
    }

    SECTION("hacksaw finish checks") {
        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_hacksaw1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            REQUIRE(dummy.activity->id() == ACT_HACKSAW);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("terrain gets converted to new terrain type") {
                CHECK(mp.ter(tripoint_bub_ms::zero()) == t_dirt);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_hacksaw1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw1);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            REQUIRE(dummy.activity->id() == ACT_HACKSAW);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == f_null);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_hacksaw2);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw2);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            REQUIRE(dummy.activity->id() == ACT_HACKSAW);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_hacksaw1);
            }
        }


        GIVEN("a tripoint_bub_ms with a valid furniture with byproducts") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_hacksaw2);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_hacksaw2);

            item& hacksaw = setup_dummy();
            setup_activity(hacksaw);

            REQUIRE(ter_test_t_hacksaw2->hacksaw->byproducts().size() == 2);

            REQUIRE(dummy.activity->id() == ACT_HACKSAW);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            const itype_id test_amount("test_rock");
            const itype_id test_random("test_2x4");

            WHEN("hacksaw acitivy finishes") {
                CHECK(dummy.activity->id() == ACT_NULL);

                THEN("player receives the items") {
                    int count_amount = 0;
                    int count_random = 0;
                    for (const auto& it : get_map().i_at(tripoint_bub_ms::zero())) {
                        // can't use switch here
                        const itype_id it_id = it->typeId();
                        if (it_id == test_amount) {
                            count_amount += it->charges;
                        } else if (it_id == test_random) {
                            count_random += 1;
                        }
                    }

                    CHECK(count_amount == 3);
                    CHECK((7 <= count_random && count_random <= 9));
                }
            }
        }
    }
}

TEST_CASE("oxytorch", "[activity][oxytorch]") {
    map& mp = get_map();
    avatar& dummy = get_avatar();

    auto setup_dummy = [&dummy]() -> item& {
        item& torch = dummy.i_add(item::spawn(itype_test_oxytorch));
        torch.ammo_set(itype_oxyacetylene, -1);
        dummy.wield(torch);

        REQUIRE(dummy.primary_weapon().typeId() == itype_test_oxytorch);
        REQUIRE(dummy.max_quality(qual_WELD) == 10);

        return torch;
    };

    auto setup_activity = [&dummy](item& torch) -> void {
        auto act = std::make_unique<
            oxytorch_activity_actor>(tripoint_bub_ms::zero(), safe_reference<item>(torch));
        act->testing = true;
        dummy.assign_activity(std::make_unique<player_activity>(std::move(act)));
    };

    SECTION("oxytorch start checks") {
        GIVEN("a tripoint_bub_ms with nothing") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_null);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_null);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            THEN("oxytorch activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with invalid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), t_dirt);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == t_dirt);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            THEN("oxytorch activity can't start") { CHECK(dummy.activity->id() == ACT_NULL); }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_oxytorch1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            THEN("oxytorch activity can start") { CHECK(dummy.activity->id() == ACT_OXYTORCH); }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_oxytorch1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            THEN("oxytorch activity can start") { CHECK(dummy.activity->id() == ACT_OXYTORCH); }
        }

        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_oxytorch1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);
            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);

            WHEN("terrain has a duration of 10 seconds") {
                REQUIRE(ter_test_t_oxytorch1->oxytorch->duration() == 10_seconds);
                THEN("moves_left is equal to 10 seconds") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(10_seconds));
                }
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_oxytorch1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);
            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);

            WHEN("furniture has a duration of 5 seconds") {
                REQUIRE(furn_t_test_f_oxytorch1->oxytorch->duration() == 5_seconds);
                THEN("moves_left is equal to 5 seconds") {
                    CHECK(dummy.activity->get_moves_left() == to_moves<int>(5_seconds));
                }
            }
        }
    }

    SECTION("oxytorch turn checks") {
        GIVEN("player is in mid activity") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_oxytorch3);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch3);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);
            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);
            process_activity(dummy);

            WHEN("player runs out of fuel") {
                REQUIRE(dummy.activity->id() == ACT_NULL);

                THEN("player recharges with fuel") {
                    welding_torch.ammo_set(itype_oxyacetylene, -1);

                    AND_THEN("player can resume the activity") {
                        setup_activity(welding_torch);
                        dummy.moves = dummy.get_speed();
                        dummy.activity->do_turn(dummy);
                        CHECK(dummy.activity->id() == ACT_OXYTORCH);
                        CHECK(dummy.activity->get_moves_left()
                              < to_moves<int>(furn_t_test_f_oxytorch3->oxytorch->duration()));
                    }
                }
            }
        }
    }

    SECTION("oxytorch finish checks") {
        GIVEN("a tripoint_bub_ms with valid terrain") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_oxytorch1);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("terrain gets converted to new terrain type") {
                CHECK(mp.ter(tripoint_bub_ms::zero()) == t_dirt);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_oxytorch1);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch1);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == f_null);
            }
        }

        GIVEN("a tripoint_bub_ms with valid furniture") {
            clear_map();
            clear_avatar();

            mp.furn_set(tripoint_bub_ms::zero(), furn_t_test_f_oxytorch2);
            REQUIRE(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch2);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            THEN("furniture gets converted to new furniture type") {
                CHECK(mp.furn(tripoint_bub_ms::zero()) == furn_t_test_f_oxytorch1);
            }
        }


        GIVEN("a tripoint_bub_ms with a valid furniture with byproducts") {
            clear_map();
            clear_avatar();

            mp.ter_set(tripoint_bub_ms::zero(), ter_test_t_oxytorch2);
            REQUIRE(mp.ter(tripoint_bub_ms::zero()) == ter_test_t_oxytorch2);

            item& welding_torch = setup_dummy();
            setup_activity(welding_torch);

            REQUIRE(ter_test_t_oxytorch2->oxytorch->byproducts().size() == 2);

            REQUIRE(dummy.activity->id() == ACT_OXYTORCH);
            process_activity(dummy);
            REQUIRE(dummy.activity->id() == ACT_NULL);

            const itype_id test_amount("test_rock");
            const itype_id test_random("test_2x4");

            WHEN("oxytorch acitivy finishes") {
                CHECK(dummy.activity->id() == ACT_NULL);

                THEN("player receives the items") {
                    int count_amount = 0;
                    int count_random = 0;
                    for (const auto& it : get_map().i_at(tripoint_bub_ms::zero())) {
                        // can't use switch here
                        const itype_id it_id = it->typeId();
                        if (it_id == test_amount) {
                            count_amount += it->charges;
                        } else if (it_id == test_random) {
                            count_random += 1;
                        }
                    }

                    CHECK(count_amount == 3);
                    CHECK((7 <= count_random && count_random <= 9));
                }
            }
        }
    }
}

/// Checks that the items cut from a wall land at the worker's feet when no tile near the wall can
/// hold items. The avatar stands on "test_t_oxytorch_half_wall" and cuts the
/// "test_t_oxytorch_wall" north of it into another half wall. Both terrains have the NOITEM flag.
/// All other tiles within 3 are "test_t_oxytorch_wall". Before the fix, the items vanished.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/6518
TEST_CASE(
    "drops_oxytorch_byproducts_at_the_feet_when_the_wall_has_no_room", "[activity][oxytorch]") {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto pos = you.bub_pos();
    const auto target = pos + point_north;
    const auto half_wall = ter_str_id("test_t_oxytorch_half_wall");
    for (const auto& p : here.points_in_radius(target, 3)) {
        here.ter_set(p, ter_str_id("test_t_oxytorch_wall"));
    }
    here.ter_set(pos, half_wall);
    auto& torch = you.i_add(item::spawn(itype_test_oxytorch));
    torch.ammo_set(itype_oxyacetylene, -1);
    you.wield(torch);
    auto act = std::make_unique<oxytorch_activity_actor>(target, safe_reference<item>(torch));
    act->testing = true;
    you.assign_activity(std::make_unique<player_activity>(std::move(act)));

    process_activity(you);

    REQUIRE(here.ter(target) == half_wall);
    const auto count_at_feet = [&](const itype_id& id) {
        auto count = 0;
        for (const auto& it : here.i_at(pos)) { count += it->typeId() == id ? it->count() : 0; }
        return count;
    };
    CHECK(count_at_feet(itype_id("test_rock")) == 3);
    const auto planks = count_at_feet(itype_id("test_2x4"));
    CHECK((7 <= planks && planks <= 9));
}

/// Checks that a player who hacks a card reader opens every locked metal door in a row that
/// reaches within 3 tiles of it. A player who swipes an ID card opens the whole 4-connected row.
/// Before the fix, a player who hacked the reader opened only the doors within 3 tiles.
/// The test hacks a science card reader. A row of 8 locked doors is 2 tiles north of it, and 3 of
/// these doors are more than 3 tiles away. A lone locked door 6 tiles east must stay locked.
/// The test sets computer skill 10, intelligence 20 and a fixed seed so that the hack succeeds.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10117
TEST_CASE("opens_the_whole_door_row_when_hacking_a_card_reader", "[activity][hacking]") {
    clear_all_state();
    rng_set_engine_seed(1);
    auto& here = get_map();
    auto& you = get_avatar();
    you.set_skill_level(skill_id("computer"), 10);
    you.int_cur = 20;
    const auto locked = ter_str_id("t_door_metal_locked");
    const auto reader = you.bub_pos() + point_north;
    here.ter_set(reader, ter_str_id("t_card_science"));
    auto row = std::vector<tripoint_bub_ms>();
    for (auto x = -1; x <= 6; ++x) {
        row.push_back(reader + point(x, -2));
        here.ter_set(row.back(), locked);
    }
    const auto lone_door = reader + point(6, 2);
    here.ter_set(lone_door, locked);
    you.assign_activity(
        std::make_unique<player_activity>(std::make_unique<hacking_activity_actor>()));
    you.activity->placement = bub_to_abs(reader);

    process_activity(you);

    REQUIRE(here.ter(reader) == ter_str_id("t_card_reader_broken"));
    CHECK(std::ranges::all_of(row, [&](const auto& p) {
        return here.ter(p) == ter_str_id("t_door_metal_c");
    }));
    CHECK(here.ter(lone_door) == locked);
}

namespace {

/// Puts the avatar at noon on the north-west corner tile of a submap. Tiles west of it are on the
/// next submap.
auto put_avatar_on_submap_corner() -> tripoint_bub_ms {
    clear_all_state();
    calendar::turn = calendar::turn_zero + 12_hours;
    get_weather().weather_id = weather_type_id("clear");
    get_weather().clear_temp_cache();
    const auto pos = tripoint_bub_ms(SEEX * 5, SEEY * 5, 0);
    g->u.setpos(pos);
    g->reset_light_level();
    // Without this the avatar keeps the seen_cache of an earlier test and does not see these tiles.
    g->m.invalidate_map_cache(pos.z());
    g->m.build_map_cache(pos.z());
    g->m.update_visibility_cache(pos.z());
    return pos;
}

} // namespace

TEST_CASE("try_fuel_fire_feeds_a_fire_on_the_next_submap", "[activity][fire]") {
    // A firewood source with 3 planks 1 tile east feeds 1 plank to a 20 minute old fire 1 tile
    // west.
    const auto pos = put_avatar_on_submap_corner();
    const auto plank = itype_id("2x4");
    g->m.trap_set(pos + point_east, trap_str_id("tr_firewood_source").id());
    for (auto i = 0; i < 3; ++i) { g->m.add_item(pos + point_east, item::spawn(plank)); }
    REQUIRE(g->m.add_field(pos + point_west, fd_fire, 1, 20_minutes));
    auto act = player_activity(activity_id("ACT_WAIT"));
    try_fuel_fire(act, g->u);
    CHECK(g->m.i_at(pos + point_east).size() == 2);
    CHECK(g->m.i_at(pos + point_west).size() == 1);
}

/// Puts a 20 minute old fire in a TEST stove that holds 3 L, 1 tile west of the avatar.
/// The firewood source 1 tile east holds a 4.4 L TEST plank and a 250 ml TEST rag.
/// Expects the rag to go into the stove and the plank to stay on the firewood source.
/// Before the fix, the avatar took the plank, which did not fit, so it landed next to the stove.
TEST_CASE(
    "try_fuel_fire_skips_fuel_too_big_for_the_fire_container", "[activity][fire][issue_542]") {
    const auto pos = put_avatar_on_submap_corner();
    const auto stove = pos + point_west;
    const auto source = pos + point_east;
    g->m.furn_set(stove, furn_str_id("test_f_small_stove"));
    g->m.trap_set(source, trap_str_id("tr_firewood_source").id());
    g->m.add_item(source, item::spawn(itype_id("test_2x4")));
    g->m.add_item(source, item::spawn(itype_id("test_rag")));
    REQUIRE(g->m.add_field(stove, fd_fire, 1, 20_minutes));
    auto act = player_activity(activity_id("ACT_WAIT"));
    try_fuel_fire(act, g->u);

    REQUIRE(g->m.i_at(stove).size() == 1);
    CHECK(g->m.i_at(stove).only_item().typeId() == itype_id("test_rag"));
    REQUIRE(g->m.i_at(source).size() == 1);
    CHECK(g->m.i_at(source).only_item().typeId() == itype_id("test_2x4"));
}

TEST_CASE("search_surroundings_spots_a_trap_on_the_next_submap", "[activity][trap]") {
    // tr_pit has visibility 0, so the 8 perception of the avatar spots it on every roll.
    const auto trap_pos = put_avatar_on_submap_corner() + point(-2, 0);
    g->m.trap_set(trap_pos, tr_pit);
    character_funcs::search_surroundings(g->u);
    CHECK(g->u.knows_trap(trap_pos));
}

/// Checks that a player with a shovel can clear floating trash.
/// The player stands west of "f_rubble_water" on "t_water_dp" and examines it.
/// After the activity, the tile must have no furniture and must still be "t_water_dp".
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/7318
TEST_CASE("clears_floating_trash_with_a_shovel", "[activity][rubble]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto pos = you.bub_pos() + point_east;
    const auto deep_water = ter_str_id("t_water_dp").id();
    g->m.ter_set(pos, deep_water);
    g->m.furn_set(pos, furn_str_id("f_rubble_water").id());
    you.i_add(item::spawn(itype_id("shovel")));
    g->m.examine(you, pos);
    process_activity(you);
    CHECK(g->m.furn(pos) == f_null);
    CHECK(g->m.ter(pos) == deep_water);
}

namespace {

/// Runs a function on its first turn and records when it is destroyed.
class probe_activity_actor: public activity_actor {
public:
    probe_activity_actor(bool& destroyed, std::function<void(player_activity&, Character&)> on_turn)
        : destroyed(destroyed),
          on_turn(std::move(on_turn)) {}
    ~probe_activity_actor() override { destroyed = true; }

    auto get_type() const -> activity_id override { return activity_id("ACT_MEDITATE"); }
    void start(player_activity&, Character&) override { progress.emplace("probe", 100); }
    void do_turn(player_activity& act, Character& who) override { on_turn(act, who); }
    void finish(player_activity& act, Character&) override { act.set_to_null(); }
    void serialize(JsonOut& jsout) const override { jsout.write_null(); }

private:
    bool& destroyed;
    std::function<void(player_activity&, Character&)> on_turn;
};

} // namespace

/// A running activity must stay alive until its turn ends when it resumes a suspended activity.
TEST_CASE("resuming_a_suspended_activity_keeps_the_running_one_alive", "[activity]") {
    clear_all_state();
    auto& dummy = get_avatar();
    const auto meditate = activity_id("ACT_MEDITATE");
    auto destroyed = false;
    auto destroyed_during_turn = false;
    dummy.assign_activity(std::make_unique<player_activity>(
        std::make_unique<probe_activity_actor>(destroyed, [&](player_activity& act, Character& who) {
            act.set_to_null();
            who.assign_activity(std::make_unique<player_activity>(meditate, 100));
            destroyed_during_turn = destroyed;
        })));
    dummy.backlog.push_front(std::make_unique<player_activity>(meditate, 5000));

    dummy.moves = 100;
    dummy.activity->do_turn(dummy);

    CHECK_FALSE(destroyed_during_turn);
    CHECK(destroyed);
    CHECK(dummy.backlog.empty());
    CHECK(dummy.activity->id() == meditate);
    CHECK(dummy.activity->moves_left == 5000);
    clear_all_state();
}

TEST_CASE("hacking_tools_use_quality_and_charges", "[activity][hacking]") {
    clear_all_state();
    auto& you = get_avatar();
    CHECK(iexamine::hacking_tools(you).empty());

    auto& hack = you.i_add(item::spawn("test_hacking_tool"));
    you.i_add(item::spawn("rock"));
    hack.ammo_set(itype_id("battery"), 24);
    CHECK(iexamine::hacking_tools(you).empty());

    hack.ammo_set(itype_id("battery"), 25);
    CHECK(iexamine::hacking_tools(you).size() == 1);
}

TEST_CASE("hacking_tool_charge_cost_is_data_driven", "[activity][hacking]") {
    clear_all_state();
    auto& you = get_avatar();

    auto& cheap = you.i_add(item::spawn("test_hacking_tool_cheap"));
    cheap.ammo_set(itype_id("battery"), 9);
    CHECK(iexamine::hacking_tools(you).empty());

    cheap.ammo_set(itype_id("battery"), 10);
    CHECK(iexamine::hacking_tools(you).size() == 1);
}

TEST_CASE("hacking_tools_use_ups_charges", "[activity][hacking]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& hack = you.i_add(item::spawn("test_hacking_tool"));
    hack.put_in(item::spawn("battery_ups"));
    REQUIRE(hack.has_flag(flag_USE_UPS));
    CHECK(iexamine::hacking_tools(you).empty());

    auto& ups = you.i_add(item::spawn("UPS_off", calendar::turn, 30));
    CHECK(iexamine::hacking_tools(you).size() == 1);

    iexamine::consume_hacking_tool_charges(you, hack);
    CHECK(hack.ammo_remaining() == 0);
    CHECK(ups.ammo_remaining() == 5);
}

TEST_CASE("hacking_tools_combine_tool_and_ups_charges", "[activity][hacking]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& hack = you.i_add(item::spawn("test_hacking_tool"));
    hack.put_in(item::spawn("battery_ups"));
    hack.ammo_set(itype_id("battery"), 10);
    REQUIRE(hack.ammo_remaining() == 10);

    auto& ups = you.i_add(item::spawn("UPS_off", calendar::turn, 14));
    CHECK(iexamine::hacking_tools(you).empty());

    ups.ammo_set(itype_id("battery"), 30);
    CHECK(iexamine::hacking_tools(you).size() == 1);

    iexamine::consume_hacking_tool_charges(you, hack);
    CHECK(hack.ammo_remaining() == 0);
    CHECK(ups.ammo_remaining() == 15);
}

TEST_CASE("hacking_tools_toggle_ups_mod", "[activity][hacking]") {
    clear_all_state();
    auto& you = get_avatar();
    auto& hack = you.i_add(item::spawn("electrohack"));
    hack.put_in(item::spawn("battery_ups_toggle"));
    REQUIRE(hack.has_use());
    REQUIRE(hack.has_flag(flag_ADD_UPS_TOGGLE));
    CHECK_FALSE(hack.has_flag(flag_USE_UPS));
    CHECK_FALSE(you.has_enough_charges(hack, false));

    you.i_add(item::spawn("UPS_off", calendar::turn, 30));
    CHECK(iexamine::hacking_tools(you).empty());

    REQUIRE(you.invoke_item(&hack, "TOGGLE_UPS_CHARGING"));
    CHECK(hack.has_flag(flag_USE_UPS));
    CHECK(you.has_enough_charges(hack, false));
    CHECK(iexamine::hacking_tools(you).size() == 1);
}
