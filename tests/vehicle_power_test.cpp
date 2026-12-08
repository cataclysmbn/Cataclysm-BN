#include "../src/map/map.h"
#include "../src/vehicle/vehicle_part.h"
#include "../src/vehicle/vehicle_selector.h"
#include "avatar.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "flag.h"
#include "game.h"
#include "game/bodypart.h"
#include "item.h"
#include "map_helpers.h"
#include "overmap/overmapbuffer.h"
#include "rng.h"
#include "state_helpers.h"
#include "type_id.h"
#include "ui.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "weather/weather.h"

#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <vector>

namespace {
const auto fuel_type_battery = itype_id("battery");
const auto fuel_type_plut_cell = itype_id("plut_cell");
const auto vpart_minireactor = vpart_id("minireactor");
const auto vpart_plut_generator = vpart_id("vp_plut_generator");

} // namespace

TEST_CASE("vehicle power with reactor and solar panels", "[vehicle][power]") {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    map& here = get_map();

    SECTION("vehicle with reactor") {
        const auto reactor_origin_abs = test_origin + tripoint_rel_ms(10, 10, 0);
        vehicle* veh_ptr = here.add_vehicle(
            vproto_id("reactor_test"), abs_to_bub(reactor_origin_abs), 0_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);

        REQUIRE(!veh_ptr->reactors.empty());
        vehicle_part& reactor = veh_ptr->part(veh_ptr->reactors.front());
        reactor.enabled = true;

        GIVEN("the reactor is empty") {
            reactor.ammo_unset();
            veh_ptr->discharge_battery(veh_ptr->fuel_left(fuel_type_battery));
            REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 0);

            WHEN("the reactor is loaded with plutonium fuel") {
                reactor.ammo_set(fuel_type_plut_cell, 1);
                REQUIRE(reactor.ammo_remaining() == 1);

                AND_WHEN("the reactor is used to power and charge the battery") {
                    veh_ptr->power_parts();
                    THEN("the reactor should be empty, and the battery should be charged") {
                        CHECK(reactor.ammo_remaining() == 0);
                        CHECK(veh_ptr->fuel_left(fuel_type_battery) == 100);
                    }
                }
            }
        }
    }

    SECTION("vehicle with reactor and perpetual plutonium generator") {
        const auto reactor_origin_abs = test_origin + tripoint_rel_ms(15, 15, 0);
        auto* veh_ptr = here.add_vehicle(
            vproto_id("reactor_plutonium_generator_test"), abs_to_bub(reactor_origin_abs),
            0_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);

        namespace ranges = std::ranges;

        const auto reactor_part_matches = [veh_ptr](const auto& id) {
            return [veh_ptr, &id](const auto part_index) {
                return veh_ptr->part_info(part_index).get_id() == id;
            };
        };
        const auto minireactor_iter =
            ranges::find_if(veh_ptr->reactors, reactor_part_matches(vpart_minireactor));
        const auto plut_generator_iter =
            ranges::find_if(veh_ptr->reactors, reactor_part_matches(vpart_plut_generator));
        REQUIRE(minireactor_iter != veh_ptr->reactors.end());
        REQUIRE(plut_generator_iter != veh_ptr->reactors.end());

        const auto minireactor_index = *minireactor_iter;
        const auto plut_generator_index = *plut_generator_iter;

        CHECK(veh_ptr->part_info(plut_generator_index).has_flag("PERPETUAL"));
        CHECK_FALSE(veh_ptr->part_info(plut_generator_index).has_flag(VPFLAG_REACTOR));

        auto& minireactor = veh_ptr->part(minireactor_index);
        auto& plut_generator = veh_ptr->part(plut_generator_index);
        CHECK(plut_generator.is_perpetual_power_source());
        CHECK_FALSE(plut_generator.is_reactor());
        minireactor.enabled = true;
        plut_generator.enabled = true;

        WHEN("the reactor electronics menu action is used") {
            auto options = std::vector<uilist_entry>{};
            auto actions = std::vector<std::function<void()>>{};
            veh_ptr->add_toggle_to_opts(options, actions, "reactor", 'r', "REACTOR");
            REQUIRE(options.size() == 1);
            REQUIRE(actions.size() == 1);
            actions.front()();

            THEN("the minireactor is toggled but the plutonium generator stays enabled") {
                CHECK_FALSE(minireactor.enabled);
                CHECK(plut_generator.enabled);
            }
        }

        WHEN("the plutonium generator enabled flag is false") {
            minireactor.enabled = false;
            plut_generator.enabled = false;

            THEN("the plutonium generator still provides reactor power") {
                CHECK(veh_ptr->is_part_on(plut_generator_index));
                CHECK(veh_ptr->max_reactor_epower_w()
                      == veh_ptr->part_info(plut_generator_index).epower);
            }
        }
    }

    SECTION("vehicle with perpetual plutonium generator") {
        const auto plut_generator_origin_abs = test_origin + tripoint_rel_ms(20, 20, 0);
        auto* veh_ptr = here.add_vehicle(
            vproto_id("plutonium_generator_test"), abs_to_bub(plut_generator_origin_abs), 0_degrees,
            0, 0);
        REQUIRE(veh_ptr != nullptr);

        namespace ranges = std::ranges;

        const auto is_plut_generator = [veh_ptr](const auto part_index) {
            return veh_ptr->part_info(part_index).get_id() == vpart_plut_generator;
        };
        const auto plut_generator_iter = ranges::find_if(veh_ptr->reactors, is_plut_generator);
        REQUIRE(plut_generator_iter != veh_ptr->reactors.end());

        const auto plut_generator_index = *plut_generator_iter;
        auto& plut_generator = veh_ptr->part(plut_generator_index);
        plut_generator.enabled = false;

        CHECK(plut_generator.is_perpetual_power_source());
        CHECK_FALSE(plut_generator.is_reactor());
        CHECK(veh_ptr->is_part_on(plut_generator_index));
        CHECK(veh_ptr->max_reactor_epower_w() == veh_ptr->part_info(plut_generator_index).epower);

        veh_ptr->discharge_battery(veh_ptr->fuel_left(fuel_type_battery));
        REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 0);

        WHEN("the plutonium generator charges the battery without fuel or enabled state") {
            for (const auto ignored : std::views::iota(0, 100)) {
                (void)ignored;
                veh_ptr->power_parts();
            }

            THEN("the battery gains charge while the generator remains untoggled") {
                CHECK(veh_ptr->fuel_left(fuel_type_battery) > 0);
                CHECK_FALSE(plut_generator.enabled);
                CHECK(veh_ptr->is_part_on(plut_generator_index));
            }
        }
    }

    SECTION("vehicle with solar panels") {
        const auto solar_origin_abs = test_origin + tripoint_rel_ms(5, 5, 0);
        vehicle* veh_ptr = here.add_vehicle(
            vproto_id("solar_panel_test"), abs_to_bub(solar_origin_abs), 0_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);

        GIVEN("it is 3 hours after sunrise, with sunny weather") {
            calendar::turn = calendar::turn_zero + calendar::season_length() + 1_days;
            const time_point start_time = sunrise(calendar::turn) + 3_hours;
            veh_ptr->update_time(start_time, false);
            get_weather().weather_override = weather_type_id("sunny");

            AND_GIVEN("the battery has no charge") {
                veh_ptr->discharge_battery(veh_ptr->fuel_left(fuel_type_battery));
                REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 0);

                WHEN("30 minutes elapse") {
                    veh_ptr->update_time(start_time + 30_minutes, false);

                    THEN("the battery should be partially charged") {
                        int charge = veh_ptr->fuel_left(fuel_type_battery) / 100;
                        CHECK(20 <= charge);
                        CHECK(charge <= 30);

                        AND_WHEN("another 30 minutes elapse") {
                            veh_ptr->update_time(start_time + 2 * 30_minutes, false);

                            THEN("the battery should be further charged") {
                                charge = veh_ptr->fuel_left(fuel_type_battery) / 100;
                                CHECK(25 <= charge);
                                CHECK(charge <= 35);
                            }
                        }
                    }
                }
            }
        }

        GIVEN("it is 3 hours after sunset, with clear weather") {
            const time_point at_night = sunset(calendar::turn) + 3_hours;
            get_weather().weather_override = weather_type_id("clear");
            veh_ptr->update_time(at_night, false);

            AND_GIVEN("the battery has no charge") {
                veh_ptr->discharge_battery(veh_ptr->fuel_left(fuel_type_battery));
                REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 0);

                WHEN("60 minutes elapse") {
                    veh_ptr->update_time(at_night + 2 * 30_minutes, false);

                    THEN("the battery should still have no charge") {
                        CHECK(veh_ptr->fuel_left(fuel_type_battery) == 0);
                    }
                }
            }
        }
    }
}

TEST_CASE("maximum reverse velocity", "[vehicle][power][reverse]") {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    map& here = get_map();

    GIVEN("a scooter with combustion engine and charged battery") {
        const auto origin_abs = test_origin + tripoint_rel_ms(10, 0, 0);
        vehicle* veh_ptr =
            here.add_vehicle(vproto_id("scooter_test"), abs_to_bub(origin_abs), 0_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);
        veh_ptr->charge_battery(600);
        REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 600);

        WHEN("the engine is started") {
            veh_ptr->start_engines();

            THEN("it can go in both forward and reverse") {
                int max_fwd = veh_ptr->max_velocity(false, true);
                int max_rev = veh_ptr->max_reverse_velocity(false, true);

                CHECK(max_rev < 0);
                CHECK(max_fwd > 0);

                AND_THEN("its maximum reverse velocity is 1/4 of the maximum forward velocity") {
                    CHECK(std::abs(max_fwd / max_rev) == 4);
                }
            }
        }
    }

    GIVEN("a scooter with an electric motor and charged battery") {
        const auto origin_abs = test_origin + tripoint_rel_ms(15, 0, 0);
        vehicle* veh_ptr = here.add_vehicle(
            vproto_id("scooter_electric_test"), abs_to_bub(origin_abs), 0_degrees, 0, 0);
        REQUIRE(veh_ptr != nullptr);
        veh_ptr->charge_battery(5000);
        REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 5000);

        WHEN("the engine is started") {
            veh_ptr->start_engines();

            THEN("it can go in both forward and reverse") {
                int max_fwd = veh_ptr->max_velocity(false, true);
                int max_rev = veh_ptr->max_reverse_velocity(false, true);

                CHECK(max_rev < 0);
                CHECK(max_fwd > 0);

                AND_THEN("its maximum reverse velocity is equal to maximum forward velocity") {
                    CHECK(std::abs(max_rev) == std::abs(max_fwd));
                }
            }
        }
    }
}

TEST_CASE("Vehicle charging station", "[vehicle][power]") {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));

    GIVEN("Vehicle with a charged battery and an active recharging station on a box") {
        const auto vehicle_origin_abs = test_origin + tripoint_rel_ms(10, 10, 0);
        vehicle* veh_ptr = g->m.add_vehicle(
            vproto_id("recharge_test"), abs_to_bub(vehicle_origin_abs), 0_degrees, 100, 0);
        REQUIRE(veh_ptr != nullptr);
        REQUIRE(veh_ptr->fuel_left(fuel_type_battery) > 1000);
        veh_ptr->update_time(calendar::turn_zero, false);

        auto cargo_part_index = veh_ptr->part_with_feature(tripoint_mnt_veh::zero(), "CARGO", true);
        REQUIRE(cargo_part_index >= 0);
        vehicle_part& cargo_part = veh_ptr->part(cargo_part_index);

        auto chargers = veh_ptr->get_parts_at(
            abs_to_bub(vehicle_origin_abs), "RECHARGE", part_status_flag::available);
        REQUIRE(chargers.size() == 1);
        chargers.front()->enabled = true;

        AND_GIVEN("Rechargable, empty battery in the station") {
            detached_ptr<item> det = item::spawn("light_battery_cell");
            item& battery = *det;
            battery.ammo_unset();
            REQUIRE(battery.ammo_remaining() == 0);
            REQUIRE(battery.has_flag(flag_RECHARGE));
            REQUIRE(!veh_ptr->add_item(cargo_part, std::move(det)));
            WHEN("An hour passes") {
                // Should use vehicle::update_time, but that doesn't do charging...
                for (const auto _ : std::views::iota(0, to_turns<int>(1_hours))) {
                    (void)_;
                    g->m.process_items();
                }

                THEN("The battery is fully charged") {
                    REQUIRE(battery.ammo_remaining() == battery.ammo_capacity());
                }
            }
        }
        AND_GIVEN("Tool with a rechargable, empty battery in the station") {
            detached_ptr<item> det = item::spawn("light_battery_cell");
            item& battery = *det;
            battery.ammo_unset();
            REQUIRE(battery.ammo_remaining() == 0);
            REQUIRE(battery.has_flag(flag_RECHARGE));
            REQUIRE(!veh_ptr->add_item(cargo_part, std::move(det)));

            det = item::spawn("soldering_iron");
            item& tool = *det;
            REQUIRE(tool.magazine_current() == nullptr);
            tool.reload(g->u, battery, 1);
            REQUIRE(!veh_ptr->add_item(cargo_part, std::move(det)));
            WHEN("An hour passes") {
                for (const auto _ : std::views::iota(0, to_turns<int>(1_hours))) {
                    (void)_;
                    g->m.process_items();
                }

                THEN("The battery is fully charged") {
                    REQUIRE(tool.ammo_remaining() == tool.ammo_capacity());
                }
            }
        }
        /// Checks that the station fills the light battery in a USE_UPS tool type without ammo.
        /// The tool type accepts no ammo, so the charges must go into the battery.
        AND_GIVEN("UPS tool without ammo type with an empty battery in the station") {
            auto det = item::spawn("test_tool_without_ammo");
            auto& tool = *det;
            tool.put_in(item::spawn("light_battery_cell"));
            tool.set_flag(flag_USE_UPS);
            REQUIRE(tool.ammo_remaining() == 0);
            REQUIRE(!veh_ptr->add_item(cargo_part, std::move(det)));
            WHEN("An hour passes") {
                for (const auto _ : std::views::iota(0, to_turns<int>(1_hours))) {
                    (void)_;
                    g->m.process_items();
                }

                THEN("The battery is fully charged") {
                    REQUIRE(tool.ammo_remaining() == tool.ammo_capacity());
                }
            }
            /// Checks that the tool keeps only the charges that the vehicle battery paid for.
            /// The station first adds all charges, then takes back the charges the vehicle
            /// cannot pay. The station gives 600 J per turn, so 10 turns give 6 charges. The
            /// vehicle has 3 charges, so the tool must end with 3 charges and the vehicle with 0.
            WHEN("The vehicle has 3 charges and 10 turns pass at once") {
                veh_ptr->discharge_battery(veh_ptr->fuel_left(fuel_type_battery) - 3, false);
                REQUIRE(veh_ptr->fuel_left(fuel_type_battery) == 3);
                g->m.process_items(10);

                THEN("The tool gets only the 3 charges that the vehicle had") {
                    CHECK(tool.ammo_remaining() == 3);
                    CHECK(veh_ptr->fuel_left(fuel_type_battery) == 0);
                }
            }
        }
        AND_GIVEN("Rechargeable tool with a rechargeable battery in the station") {
            detached_ptr<item> battery_det = item::spawn("light_battery_cell");
            item& battery = *battery_det;
            battery.ammo_unset();
            REQUIRE(battery.ammo_remaining() == 0);
            REQUIRE(battery.has_flag(flag_RECHARGE));

            detached_ptr<item> tool_det = item::spawn("smart_phone_music");
            item& tool = *tool_det;
            REQUIRE(tool.has_flag(flag_RECHARGE));
            tool.put_in(std::move(battery_det));
            REQUIRE(tool.ammo_remaining() == 0);
            REQUIRE(!veh_ptr->add_item(cargo_part, std::move(tool_det)));

            WHEN("cargo recharge targets are cached") {
                const auto targets = veh_ptr->get_cargo_recharge_targets();

                THEN("only the outer rechargeable item is cached") {
                    REQUIRE(targets.size() == 1);
                    CHECK(targets.front().target == &tool);
                    CHECK(targets.front().target != &battery);
                }
            }
        }
    }
}

TEST_CASE("vehicle battery buckets tolerate overfull batteries", "[vehicle][power]") {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));

    vehicle* const veh_ptr = get_map().add_vehicle(
        vproto_id("none"), bub_test_origin() + tripoint_rel_ms(10, 10, 0), 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    const auto battery_part =
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("storage_battery"), true);
    REQUIRE(battery_part >= 0);

    vehicle_part& battery = veh_ptr->part(battery_part);
    const auto capacity = battery.ammo_capacity();
    REQUIRE(capacity > 0);
    battery.ammo_set(fuel_type_battery, capacity);
    battery.get_base().contents.front().charges = capacity + 50;
    REQUIRE(battery.ammo_remaining() > battery.ammo_capacity());

    CHECK(veh_ptr->discharge_battery(1, false) == 0);
    CHECK(battery.ammo_remaining() == capacity + 49);
}

/// Checks that the `epower` of a wind turbine is in W per m/s of wind.
/// The test sets 36 km/h, which is 10 m/s, and expects 10 * epower W.
TEST_CASE("gives wind turbine epower in W per m/s", "[vehicle][power]") {
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    vehicle* const veh_ptr =
        get_map().add_vehicle(vproto_id("none"), tripoint_bub_ms(10, 10, 0), 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);

    const auto turbine =
        veh_ptr->install_part(tripoint_mnt_veh::zero(), vpart_id("test_wind_turbine"), true);
    REQUIRE(turbine >= 0);
    // A forest on the overmap halves the wind.
    ACTIVE_OVERMAP_BUFFER
        .ter_set(project_to<coords::omt>(veh_ptr->abs_ms_location()), oter_id("field"));
    get_weather().windspeed = units::from_kmh(36);

    CHECK(veh_ptr->total_wind_epower_w() == 10 * veh_ptr->part_info(turbine).epower);
}

/// Checks that vehicle lights turn off when the battery is empty.
/// "test_aisle_lights" draw 10 W, less than one battery unit per turn. In most turns the draw
/// rounded to zero, so the game found no deficit and left the lights on. The test turns the light
/// on and runs one power turn with an empty battery and with a charged battery. The light must turn
/// off only with the empty battery. The test fixes the seed so that the draw rounds to zero.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/9811
TEST_CASE("turns_lights_off_once_the_battery_is_empty", "[vehicle][power]") {
    const auto charged = GENERATE(true, false);
    CAPTURE(charged);
    clear_all_state();
    build_test_map(ter_id("t_pavement"));
    rng_set_engine_seed(1);
    auto* const veh =
        get_map().add_vehicle(vproto_id("none"), tripoint_bub_ms(10, 10, 0), 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical"), true) >= 0);
    const auto battery =
        veh->install_part(tripoint_mnt_veh::zero(), vpart_id("test_storage_battery"), true);
    const auto light =
        veh->install_part(tripoint_mnt_veh::zero(), vpart_id("test_aisle_lights"), true);
    REQUIRE(battery >= 0);
    REQUIRE(light >= 0);
    if (charged) { veh->part(battery).ammo_set(fuel_type_battery, 100); }
    REQUIRE((veh->fuel_left(fuel_type_battery) > 0) == charged);
    veh->part(light).enabled = true;

    veh->power_parts();

    CHECK(veh->part(light).enabled == charged);
}
