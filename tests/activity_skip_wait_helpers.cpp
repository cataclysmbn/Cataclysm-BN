#include "activity_skip_wait_helpers.h"

#include "../src/map/map.h"
#include "../src/overmap/overmap.h"
#include "../src/overmap/overmapbuffer.h"
#include "action_time_scale.h"
#include "avatar.h"
#include "clzones.h"
#include "effect.h"
#include "game.h"
#include "map/field_type.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap.h"
#include "map_helpers.h"
#include "player_activity.h"
#include "state_helpers.h"
#include "timed_event.h"
#include "weather/weather.h"

namespace {

auto build_town() -> void {
    auto& here = get_map();
    const auto wall = ter_id("t_brick_wall");
    const auto floor = ter_id("t_floor");
    const auto roof = ter_id("t_flat_roof");
    for (auto x = 0; x < here.getmapsize() * SEEX; ++x) {
        for (const auto side : {-1, 1}) {
            for (auto d = 3; d <= 10; ++d) {
                for (auto z = 0; z <= 2; ++z) {
                    const auto edge = d == 3 || d == 10 || x % 12 == 0;
                    const auto door = d == 3 && x % 12 == 6 && z == 0;
                    here.ter_set(
                        tripoint_bub_ms(x, 66 + side * d, z),
                        z == 2 ? roof
                        : edge && !door
                            ? wall
                            : floor);
                }
            }
        }
    }
    for (auto i = 0; i < 12; ++i) {
        spawn_test_monster("mon_cow", tripoint_bub_ms(20 + i * 8, 66 + (i % 2 ? 2 : -2), 0));
    }
}

auto build_fireplace() -> void {
    auto& here = get_map();
    const auto fire = g->u.bub_pos() + fireplace_fire;
    const auto pile = g->u.bub_pos() + fireplace_pile;
    here.furn_set(fire, furn_str_id("f_fireplace"));
    here.add_item(fire, item::spawn(itype_id("splinter")));
    here.add_field(fire, fd_fire, 1);
    for (auto i = 0; i < 30; ++i) { here.add_item(pile, item::spawn(itype_id("2x4"))); }
    const auto pile_abs = bub_to_abs(pile);
    zone_manager::get_manager()
        .add("firewood", zone_type_id("SOURCE_FIREWOOD"), faction_id("your_followers"), false, true,
             pile_abs, pile_abs);
}

auto build_hay_fire() -> void {
    auto& here = get_map();
    const auto start = g->u.bub_pos() + hay_row_start;
    for (auto i = 0; i < hay_row_length; ++i) {
        here.furn_set(start + point(i, 0), furn_str_id("f_hay"));
    }
    here.add_field(start + point(9, 0), fd_fire, 3);
}

} // namespace

auto setup_wait_scene(const wait_scene scene) -> void {
    clear_all_state();
    // Stay in the center submap. A move to another submap shifts the map, and the new edge
    // submaps keep terrain from earlier tests, such as a pit where the town scene puts a cow.
    g->place_player(tripoint_bub_ms(g_half_mapsize_x + 6, g_half_mapsize_y + 6, 0));
    // Need to clear all sources of monsters (e.g. anthills) or the skip window will end.
    const auto map_omts = point_range<point_abs_omt>(
        project_to<coords::omt>(g->m.get_abs_sub()),
        project_to<coords::omt>(
            g->m.get_abs_sub() + point_rel_sm(g->m.getmapsize() - 1, g->m.getmapsize() - 1)));
    for (const auto omt : map_omts) {
        ACTIVE_OVERMAP_BUFFER.get_om_global(omt).om->clear_mon_groups();
    }
    g->m.clear_spawns();
    clear_creatures();
    calendar::turn = calendar::turn_zero + 12_hours;
    // Each turn stamps the simulated submaps with the current turn. Stamp them after the time
    // change too, or a skip window ages them by the time between an earlier test and this one.
    MAPBUFFER.for_each_simulated_submap([](const tripoint_abs_sm&, submap& sm) {
        sm.last_touched = calendar::turn;
    });
    zone_manager::reset_manager();
    if (scene == wait_scene::town) { build_town(); }
    if (scene == wait_scene::fireplace) { build_fireplace(); }
    if (scene == wait_scene::hay_fire) { build_hay_fire(); }

    // A wait in an earlier test leaves the next skip window check at its end turn.
    g->reset_activity_fixed_window();
    g->timed_events = timed_event_manager{};

    auto& weather = get_weather();
    weather.weather_id = weather_type_id("clear");
    weather.nextweather = calendar::turn + 10_minutes;
    weather.temperature = 18_c;
    weather.clear_temp_cache();

    g->reset_light_level();
    g->m.invalidate_map_cache(g->get_levz());
    g->m.build_map_cache(g->get_levz(), true);
    g->new_game = false;
}

auto hold_weather(const weather_type_id& weather, const units::temperature temperature) -> void {
    auto& w = get_weather();
    w.weather_id = weather;
    w.temperature = temperature;
    w.nextweather = calendar::turn + 3_hours;
    // A weather update also runs when the player is in a different submap than at the last one.
    w.last_weather_position = g->u.abs_pos();
    w.clear_temp_cache();
}

auto run_activity(const time_duration& limit) -> std::expected<wait_end_state, std::string> {
    auto& u = g->u;
    u.set_moves(100);
    const auto start_turn = calendar::turn;
    // do_turn on a dead avatar opens the last words prompt, which never returns in a test.
    const auto is_over = [&] { return u.is_dead_state() || g->uquit != QUIT_NO; };
    const auto died = [&] {
        const auto* killer = u.get_killer();
        return std::unexpected(string_format(
            "avatar died after %d turns, killer: %s", to_turns<int>(calendar::turn - start_turn),
            killer ? killer->disp_name() : "none"));
    };
    if (is_over()) { return died(); }
    // The avatar resumes this wait when the activity ends. Without it, moves left over in that
    // turn make do_turn wait for player input.
    const auto idle = activity_id("ACT_WAIT_NPC");
    u.backlog.push_back(std::make_unique<player_activity>(idle, to_moves<int>(1_hours)));
    u.backlog.back()->auto_resume = true;
    auto calls = 0;
    while (u.activity && *u.activity && u.activity->id() != idle
           && calendar::turn < start_turn + limit + 1_minutes) {
        ++calls;
        if (g->do_turn() || is_over()) { return died(); }
    }
    u.cancel_activity();
    u.backlog.clear();

    auto state = wait_end_state{
        .stored_kcal = u.get_stored_kcal(),
        .thirst = u.get_thirst(),
        .fatigue = u.get_fatigue(),
        .stamina = u.get_stamina(),
        .body_temperature = {},
        .morale = u.get_morale_level(),
        .effect_durations = {},
        .turn = calendar::turn,
        .do_turn_calls = calls,
        .tick_turns = action_time_scale::calendar_turns_this_tick(),
    };
    for (const auto& bp : u.get_all_body_parts()) {
        state.body_temperature[bp.id()] = u.get_part_temp_cur(bp);
    }
    for (const auto& [type, per_part] : u.get_effects()) {
        for (const auto& [bp, eff] : per_part) {
            state.effect_durations[type.str() + ":" + bp.str()] = eff.get_duration();
        }
    }
    return state;
}

auto wait_through_activity(const time_duration& duration)
    -> std::expected<wait_end_state, std::string> {
    const auto end_turn = calendar::turn + duration;
    g->u.assign_activity(activity_id("ACT_WAIT"), to_moves<int>(duration), 0);
    auto state = run_activity(duration);
    if (state && state->turn < end_turn) {
        return std::unexpected(
            string_format("wait ended %d turns early", to_turns<int>(end_turn - state->turn)));
    }
    return state;
}

auto start_cracking(const time_duration& duration) -> void {
    const auto safe = g->u.bub_pos() + point_east;
    g->m.furn_set(safe, furn_str_id("f_safe_l"));
    g->u.assign_activity(activity_id("ACT_CRACKING"), to_moves<int>(duration));
    g->u.activity->placement = bub_to_abs(safe);
}

auto start_auto_mining(const time_duration& duration) -> void {
    const auto rock = g->u.bub_pos() + point_west;
    g->m.ter_set(rock, ter_id("t_rock"));
    g->u.assign_activity(activity_id("ACT_PICKAXE"), to_moves<int>(duration * 2), 0);
    g->u.activity->placement = bub_to_abs(rock);
    g->u.defer_move(rock);
}
