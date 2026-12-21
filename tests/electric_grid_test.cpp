#include "../src/map/map.h"
#include "../src/map/submap.h"
#include "../src/map/wind_tile.h"
#include "../src/overmap/overmap.h"
#include "../src/overmap/overmapbuffer.h"
#include "../src/vehicle/vehicle_part.h"
#include "active_tile_data.h"
#include "active_tile_data_def.h"
#include "avatar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "distribution_grid.h"
#include "flag.h"
#include "game.h"
#include "json.h"
#include "map/mapbuffer.h"
#include "map_helpers.h"
#include "overmap/overmapbuffer_registry.h"
#include "state_helpers.h"
#include "stringmaker.h"
#include "vehicle/vehicle.h"
#include "weather/weather.h"
#include "weather/wind_power.h"

#include <algorithm>
#include <memory>
#include <sstream>
#include <vector>

static furn_str_id f_battery("f_battery");
static furn_str_id f_cable_connector("f_cable_connector");
static furn_str_id f_floor_lamp("f_floor_lamp");
static furn_str_id f_recharge_station("f_recharge_station");
static furn_str_id f_floor_lamp_on("f_floor_lamp_on");
static furn_str_id f_solar_unit("f_solar_unit");
static furn_str_id f_turbine_unit("f_turbine_unit");
static furn_str_id f_wind_turbine_rotor("f_wind_turbine_rotor");
static furn_str_id f_xl_turbine_unit("f_xl_turbine_unit");

static itype_id itype_battery("battery");

static inline void test_grid_veh(distribution_grid& grid, vehicle& veh, battery_tile& battery) {
    CAPTURE(veh.fuel_capacity(itype_battery));
    CAPTURE(battery.max_stored);
    WHEN("the vehicle is fully charged and battery is discharged") {
        veh.charge_battery(veh.fuel_capacity(itype_battery), false);
        REQUIRE(veh.fuel_left(itype_battery, false) == veh.fuel_capacity(itype_battery));
        REQUIRE(battery.get_resource() == 0);
        REQUIRE(grid.get_resource() == veh.fuel_capacity(itype_battery));
        AND_WHEN("the grid is discharged without energy in battery") {
            int deficit = grid.mod_resource(-(grid.get_resource() - 10));
            CHECK(deficit == 0);
            THEN("the power is drained from vehicle") {
                CHECK(grid.get_resource() == 10);
                CHECK(veh.fuel_left(itype_battery, false) == 10);
            }
        }

        AND_WHEN("the vehicle is charged despite being full") {
            int excess = veh.charge_battery(10);
            THEN("the grid contains the added energy") {
                CHECK(excess == 0);
                CHECK(grid.get_resource() == veh.fuel_left(itype_battery, false) + 10);
                AND_THEN("the added energy is in the battery") {
                    CHECK(battery.get_resource() == 10);
                }
            }
        }
    }

    WHEN("the battery is fully charged and vehicle is discharged") {
        int excess = battery.mod_resource(battery.max_stored);
        REQUIRE(excess == 0);
        REQUIRE(battery.get_resource() == battery.max_stored);
        REQUIRE(veh.fuel_left(itype_battery, false) == 0);
        REQUIRE(grid.get_resource() == battery.get_resource());
        AND_WHEN("the vehicle is discharged despite being empty") {
            int deficit = veh.discharge_battery(10, true);
            THEN("the grid provides the needed power") {
                CHECK(deficit == 0);
                AND_THEN("this power comes from the battery") {
                    CHECK(battery.get_resource() == battery.max_stored - 10);
                }
            }
        }

        AND_WHEN("the grid is charged some more") {
            int excess = grid.mod_resource(10);
            THEN("the grid contains the added energy") {
                CHECK(excess == 0);
                CHECK(grid.get_resource() == battery.max_stored + 10);
                AND_THEN("the added energy is in the vehicle") {
                    CHECK(veh.fuel_left(itype_battery, false) == 10);
                }
            }
        }
    }
}

static void connect_grid_vehicle(
    vehicle& veh, vehicle_connector_tile& connector, const tripoint_abs_ms& connector_abs_pos) {
    const tripoint_mnt_veh cable_part_pos;
    vehicle_part
        source_part(vpart_id("jumper_cable"), cable_part_pos, item::spawn("jumper_cable"), &veh);
    source_part.target.first = connector_abs_pos;
    source_part.target.second = connector_abs_pos;
    source_part.set_flag(vehicle_part::targets_grid);
    connector.connected_vehicles.clear();
    connector.connected_vehicles.emplace_back(veh.abs_ms_location());
    int part_index = veh.install_part(cable_part_pos, std::move(source_part));

    REQUIRE(part_index >= 0);
}

struct grid_setup {
    distribution_grid& grid;
    vehicle& veh;
    battery_tile& battery;
};

/// Removes the grid links of every OMT that the map covers on its own z-level, 0. Specials such as
/// a nuclear plant link their OMTs to the z-levels above and below. A grid that reaches an
/// unloaded submap loses the furniture that the test places.
static void clear_grid_connections(map& m) {
    const auto first = project_to<coords::omt>(m.get_abs_sub());
    const auto last = project_to<coords::omt>(
        m.get_abs_sub() + point(m.getmapsize() - 1, m.getmapsize() - 1));
    for (auto x = first.x(); x <= last.x(); ++x) {
        for (auto y = first.y(); y <= last.y(); ++y) {
            auto om = ACTIVE_OVERMAP_BUFFER.get_om_global(point_abs_omt(x, y));
            om.om->set_electric_grid_connections(om.local, {});
        }
    }
}

static auto set_up_grid(map& m) -> grid_setup {
    // TODO: clear_grids()
    clear_grid_connections(m);

    const auto z = g->u.abs_pos().z();
    const auto vehicle_local_pos = tripoint_bub_ms(10, 10, z);
    const auto connector_local_pos = tripoint_bub_ms(13, 10, z);
    const auto battery_local_pos = tripoint_bub_ms(14, 10, z);
    const auto connector_abs_pos = tripoint_abs_ms(map_local_to_abs(m, connector_local_pos));
    const auto battery_abs_pos = tripoint_abs_ms(map_local_to_abs(m, battery_local_pos));
    m.furn_set(connector_local_pos, f_cable_connector);
    m.furn_set(battery_local_pos, f_battery);
    vehicle* veh = m.add_vehicle(vproto_id("car"), vehicle_local_pos, 0_degrees, 0, 0, false);
    vehicle_connector_tile* grid_connector = active_tiles::furn_at<vehicle_connector_tile>(
        connector_abs_pos);
    battery_tile* battery = active_tiles::furn_at<battery_tile>(battery_abs_pos);

    CAPTURE(connector_abs_pos);
    CAPTURE(battery_abs_pos);
    REQUIRE(veh);
    REQUIRE(grid_connector);
    REQUIRE(battery);

    connect_grid_vehicle(*veh, *grid_connector, connector_abs_pos);

    distribution_grid& grid = get_distribution_grid_tracker().grid_at(connector_abs_pos);
    REQUIRE(!grid.empty());
    REQUIRE(&grid == &get_distribution_grid_tracker().grid_at(battery_abs_pos));
    return grid_setup{grid, *veh, *battery};
}

TEST_CASE("grid_and_vehicle_in_bubble", "[grids][vehicle]") {
    clear_all_state();
    move_player_out_of_the_way();
    GIVEN("vehicle and battery are on one grid") {
        auto setup = set_up_grid(get_map());
        test_grid_veh(setup.grid, setup.veh, setup.battery);
    }
}

TEST_CASE("grid_and_vehicle_outside_bubble", "[grids][vehicle]") {
    clear_all_state();
    move_player_out_of_the_way();
    map& m = get_map();
    const auto old_abs_sub = m.get_abs_sub();
    // Load the bubble back at old_abs_sub at the end, so that clear_all_state() in the next test
    // deletes the car and the grid of this test. Else the car stays outside the bubble, and a later
    // test that moves the bubble over it fails with "lost grid" for the car's cable.
    const auto restore_bubble = on_out_of_scope([&]() { m.load(old_abs_sub, true); });
    // Ugly: we move the real map instead of the detached test map to reuse clear_map() results
    m.load(m.get_abs_sub() + point(m.getmapsize(), 0), true);
    GIVEN("vehicle and battery are on one grid") {
        map tm(2);
        tm.load(old_abs_sub, false);
        auto setup = set_up_grid(tm);
        test_grid_veh(setup.grid, setup.veh, setup.battery);
    }
}

struct grid_setup_consumer {
    distribution_grid& grid;
    steady_consumer_tile& consumer;
    battery_tile& battery;
    tripoint_abs_ms consumer_pos;
};

struct grid_setup_watcher {
    distribution_grid& grid;
    charge_watcher_tile& watcher;
    battery_tile& battery;
    tripoint_abs_ms watcher_pos;
};

template <typename T, typename S>
static auto set_up_grid_with_consumer(map& m, const furn_str_id& act_tile_id) -> S {
    // TODO: clear_grids()
    const auto z = g->u.abs_pos().z();
    clear_grid_connections(m);

    const auto act_local_pos = tripoint_bub_ms(13, 10, z);
    const auto battery_local_pos = tripoint_bub_ms(14, 10, z);
    const auto act_abs_pos = tripoint_abs_ms(map_local_to_abs(m, act_local_pos));
    const auto battery_abs_pos = tripoint_abs_ms(map_local_to_abs(m, battery_local_pos));
    m.furn_set(act_local_pos, act_tile_id);
    m.furn_set(battery_local_pos, f_battery);
    T* act_tile = active_tiles::furn_at<T>(act_abs_pos);
    battery_tile* battery = active_tiles::furn_at<battery_tile>(battery_abs_pos);

    CAPTURE(act_abs_pos);
    CAPTURE(battery_abs_pos);
    REQUIRE(act_tile);
    REQUIRE(battery);

    distribution_grid& grid = get_distribution_grid_tracker().grid_at(act_abs_pos);
    REQUIRE(!grid.empty());
    REQUIRE(&grid == &get_distribution_grid_tracker().grid_at(battery_abs_pos));
    return S{grid, *act_tile, *battery, act_abs_pos};
}

static void require_empty_queue(const grid_furn_transform_queue& q) {
    static const grid_furn_transform_queue empty_queue;
    REQUIRE(q == empty_queue);
}

static void test_steady_consumer(grid_setup_consumer& setup) {
    grid_furn_transform_queue& tf_queue = get_distribution_grid_tracker().get_transform_queue();
    auto _cleanup = on_out_of_scope([&]() { tf_queue.clear(); });

    distribution_grid& grid = setup.grid;
    steady_consumer_tile& consumer = setup.consumer;
    battery_tile& battery = setup.battery;

    CAPTURE(battery.max_stored);
    CAPTURE(consumer.power);
    CAPTURE(consumer.consume_every);
    CAPTURE(consumer.transform.id);
    REQUIRE(consumer.consume_every > 1_seconds);

    WHEN("the battery is fully charged") {
        int excess = battery.mod_resource(battery.max_stored);
        REQUIRE(excess == 0);
        REQUIRE(battery.get_resource() == battery.max_stored);
        REQUIRE(grid.get_resource() == battery.get_resource());

        AND_WHEN("1 consumer tick passes") {
            time_point to = calendar::turn + consumer.consume_every;
            grid.update(to);
            THEN("the battery has been drained by specified amount per tick") {
                REQUIRE(grid.get_resource() == battery.max_stored - consumer.power);
                require_empty_queue(tf_queue);
            }
        }

        AND_WHEN("less than 1 consumer tick passes") {
            time_point to = calendar::turn + consumer.consume_every - 1_seconds;
            grid.update(to);
            THEN("no changes") {
                REQUIRE(grid.get_resource() == battery.max_stored);
                require_empty_queue(tf_queue);
            }

            AND_WHEN("3 consumer ticks pass") {
                to += consumer.consume_every * 3;
                grid.update(to);
                THEN("the battery has been drained by 3x specified amount per tick") {
                    REQUIRE(grid.get_resource() == battery.max_stored - consumer.power * 3);
                    require_empty_queue(tf_queue);
                }
            }
        }
    }

    WHEN("the battery has power for 1 consumer tick") {
        int excess = battery.mod_resource(3);
        REQUIRE(excess == 0);
        REQUIRE(battery.get_resource() == 3);
        REQUIRE(grid.get_resource() == battery.get_resource());

        AND_WHEN("1 consumer tick passes") {
            time_point to = calendar::turn + consumer.consume_every;
            grid.update(to);
            THEN("the battery has been fully drained") {
                REQUIRE(grid.get_resource() == 0);
                require_empty_queue(tf_queue);
            }
        }

        AND_WHEN("less than 1 consumer tick passes") {
            time_point to = calendar::turn + consumer.consume_every - 1_seconds;
            grid.update(to);
            THEN("no changes") {
                REQUIRE(grid.get_resource() == 3);
                require_empty_queue(tf_queue);
            }

            AND_WHEN("3 consumer ticks pass") {
                to += consumer.consume_every * 3;
                grid.update(to);
                THEN("the battery has been fully drained, and transform has been queued") {
                    REQUIRE(grid.get_resource() == 0);

                    grid_furn_transform_queue single_dead_lamp;
                    single_dead_lamp
                        .add(setup.consumer_pos, f_floor_lamp, "The lamp flickers and dies.");

                    REQUIRE(tf_queue == single_dead_lamp);
                }
            }
        }
    }
}

static void test_charge_watcher(grid_setup_watcher& setup) {
    grid_furn_transform_queue& tf_queue = get_distribution_grid_tracker().get_transform_queue();
    auto _cleanup = on_out_of_scope([&]() { tf_queue.clear(); });

    distribution_grid& grid = setup.grid;
    charge_watcher_tile& watcher = setup.watcher;
    battery_tile& battery = setup.battery;

    CAPTURE(battery.max_stored);
    CAPTURE(watcher.min_power);
    CAPTURE(watcher.transform.id);

    WHEN("battery charge < watcher limit") {
        int excess = battery.mod_resource(3);
        REQUIRE(excess == 0);
        REQUIRE(battery.get_resource() == 3);
        REQUIRE(grid.get_resource() == battery.get_resource());

        AND_WHEN("1 turn passes") {
            time_point to = calendar::turn + 1_seconds;
            grid.update(to);

            THEN("nothing happens") { require_empty_queue(tf_queue); }
        }
    }

    WHEN("battery charge >= watcher limit") {
        int excess = battery.mod_resource(5);
        REQUIRE(excess == 0);
        REQUIRE(battery.get_resource() == 5);
        REQUIRE(grid.get_resource() == battery.get_resource());

        AND_WHEN("1 turn passes") {
            time_point to = calendar::turn + 1_seconds;
            grid.update(to);

            THEN("transform has been queued") {
                grid_furn_transform_queue single_lit_lamp;
                single_lit_lamp.add(setup.watcher_pos, f_floor_lamp_on, "The lamp lights up.");

                REQUIRE(tf_queue == single_lit_lamp);
            }
        }
    }
}

TEST_CASE("steady_consumer_in_bubble", "[grids][!mayfail]") {
    clear_all_state();
    calendar::turn = calendar::turn_zero;
    move_player_out_of_the_way();

    GIVEN("consumer and battery are on one grid") {
        grid_setup_consumer setup = set_up_grid_with_consumer<
            steady_consumer_tile, grid_setup_consumer>(get_map(), f_floor_lamp_on);
        test_steady_consumer(setup);
    }
}

TEST_CASE("charge_watcher_in_bubble", "[grids][!mayfail]") {
    clear_all_state();
    calendar::turn = calendar::turn_zero;
    move_player_out_of_the_way();

    GIVEN("watcher and battery are on one grid") {
        grid_setup_watcher setup = set_up_grid_with_consumer<
            charge_watcher_tile, grid_setup_watcher>(get_map(), f_floor_lamp);
        test_charge_watcher(setup);
    }
}

TEST_CASE("grid_furn_transform_queue_in_bubble", "[grids]") {
    clear_all_state();
    calendar::turn = calendar::turn_zero;
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();

    const auto pos_local = tripoint_bub_ms(22, 7, z);
    const auto pos_abs = tripoint_abs_ms(map_local_to_abs(get_map(), pos_local));

    grid_furn_transform_queue tf_queue;
    tf_queue.add(pos_abs, f_floor_lamp_on, "");

    CAPTURE(pos_abs);
    REQUIRE(get_map().furn(pos_local).id() != f_floor_lamp_on);
    REQUIRE(active_tiles::furn_at<active_tile_data>(pos_abs) == nullptr);

    tf_queue.apply(MAPBUFFER, get_distribution_grid_tracker(), get_player_character(), get_map());

    REQUIRE(get_map().furn(pos_local).id() == f_floor_lamp_on);
    REQUIRE(active_tiles::furn_at<steady_consumer_tile>(pos_abs) != nullptr);
}

TEST_CASE("grid_furn_transform_queue_outside_bubble", "[grids]") {
    clear_all_state();
    calendar::turn = calendar::turn_zero;
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();

    const auto pos_local = tripoint_bub_ms(22, 7, z);
    const auto pos_abs = tripoint_abs_ms(map_local_to_abs(get_map(), pos_local));
    tripoint_abs_sm pos_abs_sm;
    point_sm_ms pos_in_sm;
    std::tie(pos_abs_sm, pos_in_sm) = project_remain<coords::sm>(pos_abs);

    // Ugly: we move the real map to have submap exist in mapbuffer only
    map& m = get_map();
    m.load(m.get_abs_sub() + point(m.getmapsize(), 0), true);

    grid_furn_transform_queue tf_queue;
    tf_queue.add(pos_abs, f_floor_lamp_on, "");

    submap* sm = nullptr;
    CAPTURE(pos_abs);
    CAPTURE(pos_abs_sm);

    sm = MAPBUFFER.lookup_submap(pos_abs_sm);
    REQUIRE(sm);
    REQUIRE(sm->get_furn(pos_in_sm).id() != f_floor_lamp_on);
    REQUIRE(active_tiles::furn_at<active_tile_data>(pos_abs) == nullptr);

    tf_queue.apply(MAPBUFFER, get_distribution_grid_tracker(), get_player_character(), get_map());

    sm = MAPBUFFER.lookup_submap(pos_abs_sm);
    REQUIRE(sm);
    REQUIRE(sm->get_furn(pos_in_sm).id() == f_floor_lamp_on);
    REQUIRE(active_tiles::furn_at<steady_consumer_tile>(pos_abs) != nullptr);
}

TEST_CASE("grid_power_stats", "[grids]") {
    clear_all_state();
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();
    clear_grid_connections(get_map());

    GIVEN("battery, solar panel and consumer on one grid") {
        const auto solar_local = tripoint_bub_ms(15, 10, z);
        const auto consumer_local = tripoint_bub_ms(13, 10, z);
        const auto battery_local = tripoint_bub_ms(14, 10, z);
        const auto solar_abs = tripoint_abs_ms(map_local_to_abs(get_map(), solar_local));
        const auto consumer_abs = tripoint_abs_ms(map_local_to_abs(get_map(), consumer_local));

        get_map().furn_set(consumer_local, f_floor_lamp_on);
        get_map().furn_set(battery_local, f_battery);
        get_map().furn_set(solar_local, f_solar_unit);

        auto& grid = get_distribution_grid_tracker().grid_at(consumer_abs);
        auto* solar = active_tiles::furn_at<solar_tile>(solar_abs);
        auto* consumer = active_tiles::furn_at<steady_consumer_tile>(consumer_abs);
        REQUIRE(consumer);

        auto [gen, cons] = grid.get_power_stat();
        THEN("grid reports solar generation and consumer power consumption") {
            CHECK(gen == solar->get_power_w());
            CHECK(cons == consumer->power);
        }
    }
}

TEST_CASE("counts_recharge_station_power_only_while_it_charges", "[grids]") {
    clear_all_state();
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();
    clear_grid_connections(get_map());

    const auto station_local = tripoint_bub_ms(13, 10, z);
    const auto station_abs = tripoint_abs_ms(map_local_to_abs(get_map(), station_local));
    get_map().furn_set(station_local, f_battery);
    get_map().furn_set(station_local + point_east, f_recharge_station);
    const auto charger_abs = station_abs + point_east;
    auto* charger = active_tiles::furn_at<charger_tile>(charger_abs);
    REQUIRE(charger);
    auto& grid = get_distribution_grid_tracker().grid_at(charger_abs);

    CHECK(grid.get_power_stat().use_w == 0);

    auto cell = item::spawn("light_battery_cell");
    cell->ammo_unset();
    get_map().add_item(station_local + point_east, std::move(cell));
    CHECK(grid.get_power_stat().use_w == charger->power);
}

/// Checks that a mounted wind turbine makes power from the wind like a vehicle wind turbine.
/// Before, the furniture made a fixed 30 W in any weather, while the vehicle part scaled with wind.
/// The test sets the global wind speed directly: calm wind must give 0 W, double wind double W,
/// and one 5-minute grid update must put that power into the grid battery.
TEST_CASE("wind_turbine_furniture_follows_wind_speed", "[grids][weather]") {
    clear_all_state();
    // Ground level: height above it adds wind, and then double wind is not double power.
    constexpr auto z = 0;
    move_player_out_of_the_way();
    clear_grid_connections(get_map());

    const auto turbine_local = tripoint_bub_ms(15, 10, z);
    const auto turbine_abs = tripoint_abs_ms(map_local_to_abs(get_map(), turbine_local));
    get_map().furn_set(turbine_local + point_west, f_battery);
    get_map().furn_set(turbine_local, f_turbine_unit);

    auto* turbine = active_tiles::furn_at<wind_tile>(turbine_abs);
    REQUIRE(turbine);
    auto& grid = get_distribution_grid_tracker().grid_at(turbine_abs);
    auto& weather = get_weather();
    const restore_on_out_of_scope<units::speed> restore_wind(weather.windspeed);

    weather.windspeed = units::speed{};
    CHECK(turbine->get_power_w(turbine_abs, grid.get_mapbuffer()) == 0);

    weather.windspeed = units::from_kmh(36);
    const auto power_at_10 = turbine->get_power_w(turbine_abs, grid.get_mapbuffer());
    CHECK(power_at_10 > 0);
    CHECK(grid.get_power_stat().gen_w == power_at_10);

    weather.windspeed = units::from_kmh(72);
    CHECK(turbine->get_power_w(turbine_abs, grid.get_mapbuffer()) == 2 * power_at_10);

    weather.windspeed = units::from_kmh(36);
    const auto stored_before = grid.get_resource();
    turbine->set_last_updated(calendar::turn);
    grid.update(calendar::turn + 5_minutes);
    // W * 300 s / 1000 = kJ, the unit of grid batteries.
    CHECK(grid.get_resource() == stored_before + power_at_10 * 300 / 1000);
}

/// Checks that turbine_wind_at() finds a wall in a dimension the player is not in.
/// A grid in such a dimension still makes power, so its walls must come from its own map buffer.
/// The test makes a blank submap in a test dimension and reads the open wind.
/// Then it puts `t_wall` on the upwind tile and expects a tenth of the open wind.
TEST_CASE("reads_wind_blocker_from_turbine_dimension", "[grids][weather]") {
    clear_all_state();
    auto& weather = get_weather();
    const auto restore_wind = restore_on_out_of_scope<units::speed>(weather.windspeed);
    weather.windspeed = units::from_kmh(32);

    const auto dim = dimension_id("wind_test_dim");
    const auto cleanup = on_out_of_scope([&] {
        MAPBUFFER_REGISTRY.unload_dimension(dim);
        unload_overmapbuffer_dimension(dim);
    });
    auto& mb = MAPBUFFER_REGISTRY.get(dim);
    const auto sm_pos = tripoint_abs_sm{200, 200, 0};
    auto blank = std::make_unique<submap>(sm_pos, dim);
    REQUIRE(mb.add_submap(sm_pos, blank));
    const auto turbine = project_to<coords::ms>(sm_pos) + point(5, 5);
    const auto open_wind = turbine_wind_at(mb, turbine);
    REQUIRE(open_wind >= units::from_kmh(16));

    const auto wall = project_remain<coords::sm>(wind_blocker_pos(turbine, weather.winddirection));
    mb.lookup_submap_in_memory(sm_pos)->set_ter(wall.remainder, ter_str_id("t_wall").id());
    CHECK(turbine_wind_at(mb, turbine) == open_wind / 10);
}

/// Checks that a wind turbine saved with the old fixed-output data becomes a `wind` tile on load.
/// A save keeps each active furniture's data, so changing the furniture JSON does not reach it.
/// The test writes `steady_consumer` data for a placed turbine and loads it as a version 29 submap.
TEST_CASE("migrates_saved_wind_turbine_to_wind_tile", "[grids]") {
    clear_all_state();
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();

    const auto turbine_local = tripoint_bub_ms(15, 10, z);
    const auto turbine_abs = tripoint_abs_ms(map_local_to_abs(get_map(), turbine_local));
    get_map().furn_set(turbine_local, f_turbine_unit);

    const auto split = project_remain<coords::sm>(turbine_abs);
    const auto& pos_in_sm = split.remainder;
    submap* sm = MAPBUFFER.lookup_submap(split.quotient_tripoint);
    REQUIRE(sm);

    const auto saved_time = calendar::turn - 1_hours;
    auto old_data = cata::poly_serialized<active_tile_data>(
        active_tile_data::create("steady_consumer"));
    old_data->set_last_updated(saved_time);
    auto saved = std::ostringstream{};
    auto jsout = JsonOut(saved);
    jsout.start_array();
    jsout.write(pos_in_sm);
    old_data.serialize(jsout);
    jsout.end_array();
    auto stream = std::istringstream(saved.str());
    auto jsin = JsonIn(stream);
    sm->load(jsin, "active_furniture", 29, project_to<coords::ms>(split.quotient_tripoint),
             get_map().get_bound_dimension());

    auto* turbine = active_tiles::furn_at<wind_tile>(turbine_abs);
    REQUIRE(turbine);
    CHECK(turbine->power == 67);
    CHECK(turbine->get_last_updated() == saved_time);
}

/// Checks that every wind turbine furniture uses the wind-driven `wind` tile and a rating
/// that grows with turbine size: small < XL < wind farm rotor.
/// The wind farm rotor once made a fixed power too, so this guards against such a regression.
TEST_CASE("wind_turbine_furniture_ratings_grow_with_size", "[grids]") {
    clear_all_state();
    constexpr auto z = 0;
    move_player_out_of_the_way();

    const auto rating_of = [&](const furn_str_id& furn, int x) {
        const auto local = tripoint_bub_ms(x, 10, z);
        get_map().furn_set(local, furn);
        const auto* tile = active_tiles::furn_at<wind_tile>(
            tripoint_abs_ms(map_local_to_abs(get_map(), local)));
        REQUIRE(tile);
        return tile->power;
    };

    const auto small = rating_of(f_turbine_unit, 10);
    const auto xl = rating_of(f_xl_turbine_unit, 13);
    const auto rotor = rating_of(f_wind_turbine_rotor, 16);
    CHECK(small < xl);
    CHECK(xl < rotor);
}

/// Checks that a recharge station fills the light battery in a USE_UPS tool type without ammo.
/// The tool type accepts no ammo, so the charges must go into the battery.
/// Puts 1000 kJ in the grid battery, then updates the 600 W station for 200 s.
TEST_CASE("recharge_station_charges_battery_in_tool_without_ammo_type", "[grids]") {
    clear_all_state();
    const auto z = g->u.abs_pos().z();
    move_player_out_of_the_way();
    clear_grid_connections(get_map());

    const auto station_local = tripoint_bub_ms(13, 10, z);
    const auto station_abs = tripoint_abs_ms(map_local_to_abs(get_map(), station_local));
    get_map().furn_set(station_local, f_battery);
    get_map().furn_set(station_local + point_east, f_recharge_station);
    const auto charger_abs = station_abs + point_east;
    auto* charger = active_tiles::furn_at<charger_tile>(charger_abs);
    REQUIRE(charger);
    auto& grid = get_distribution_grid_tracker().grid_at(charger_abs);
    grid.mod_resource(1000);

    auto tool = item::spawn("test_tool_without_ammo");
    auto& tool_ref = *tool;
    tool->put_in(item::spawn("light_battery_cell"));
    tool->set_flag(flag_USE_UPS);
    get_map().add_item(station_local + point_east, std::move(tool));

    charger->update(charger->get_last_updated() + 200_seconds, charger_abs, grid);

    CHECK(tool_ref.ammo_remaining() == tool_ref.ammo_capacity());
}

namespace {

/// Places a battery 13 tiles east and 10 tiles south of the map corner and returns its position.
auto place_battery_in_bubble() -> tripoint_abs_ms {
    const auto local = tripoint_bub_ms(13, 10, g->u.abs_pos().z());
    get_map().furn_set(local, f_battery);
    return tripoint_abs_ms(map_local_to_abs(get_map(), local));
}

/// A submap 1000 submaps west of `p`. No test generates it, so it is not in memory or on disk.
auto far_west_of(const tripoint_abs_ms& p) -> tripoint_abs_sm {
    return project_to<coords::sm>(p) + tripoint(-1000, 0, 0);
}

} // namespace

/// Builds a grid whose first submap is missing and whose second submap holds a battery.
/// The grid must still list the battery. Before the fix, the grid stopped at the missing submap
/// and was empty.
TEST_CASE("keeps_grid_tiles_after_a_missing_submap", "[grids]") {
    clear_all_state();
    const auto battery_abs = place_battery_in_bubble();
    const auto missing = far_west_of(battery_abs);
    REQUIRE(MAPBUFFER.lookup_submap(missing) == nullptr);

    const auto grid = distribution_grid({missing, project_to<coords::sm>(battery_abs)}, MAPBUFFER);

    CHECK(std::ranges::contains(grid.get_contents(), battery_abs));
}

/// Builds a grid over a far submap and the bubble, each with a battery, then unloads the far
/// submap without saving it. An update must still reach the battery in the bubble. Before the
/// fix, the update stopped at the unloaded submap, which comes first in the grid.
TEST_CASE("updates_grid_tiles_after_a_submap_unloads", "[grids]") {
    clear_all_state();
    calendar::turn = calendar::turn_zero;
    const auto battery_abs = place_battery_in_bubble();
    const auto far = far_west_of(battery_abs);
    auto far_sm = std::make_unique<submap>(far, get_map().get_bound_dimension());
    REQUIRE(MAPBUFFER.add_submap(far, far_sm));
    auto tf_queue = grid_furn_transform_queue();
    tf_queue.add(project_combine(far, point_sm_ms(0, 0)), f_battery, "");
    tf_queue.apply(MAPBUFFER, get_distribution_grid_tracker(), get_player_character(), get_map());

    auto grid = distribution_grid({far, project_to<coords::sm>(battery_abs)}, MAPBUFFER);
    REQUIRE(grid.get_contents().size() == 2);
    MAPBUFFER.unload_omt(project_to<coords::omt>(far), false);
    grid.update(calendar::turn + 1_hours);

    auto* battery = active_tiles::furn_at<battery_tile>(battery_abs);
    REQUIRE(battery);
    CHECK(battery->get_last_updated() == calendar::turn + 1_hours);
}

/// Queues a lamp on a missing submap, then a lamp in the bubble. Applying the queue must still
/// place the lamp in the bubble. Before the fix, the queue stopped at the missing submap and
/// dropped the rest.
TEST_CASE("applies_queued_furniture_after_a_missing_submap", "[grids]") {
    clear_all_state();
    const auto local = tripoint_bub_ms(22, 7, g->u.abs_pos().z());
    const auto lamp_abs = tripoint_abs_ms(map_local_to_abs(get_map(), local));
    const auto missing = far_west_of(lamp_abs);
    REQUIRE(MAPBUFFER.lookup_submap(missing) == nullptr);

    auto tf_queue = grid_furn_transform_queue();
    tf_queue.add(project_combine(missing, point_sm_ms(0, 0)), f_floor_lamp_on, "");
    tf_queue.add(lamp_abs, f_floor_lamp_on, "");
    tf_queue.apply(MAPBUFFER, get_distribution_grid_tracker(), get_player_character(), get_map());

    CHECK(get_map().furn(local).id() == f_floor_lamp_on);
}
