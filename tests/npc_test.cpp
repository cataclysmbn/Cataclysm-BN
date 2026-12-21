#include "../src/map/map.h"
#include "../src/overmap/overmapbuffer.h"
#include "../src/vehicle/vehicle_part.h"
#include "../src/vehicle/vpart_position.h"
#include "action_time_scale.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "craft_command.h"
#include "faction.h"
#include "game.h"
#include "item.h"
#include "itype.h"
#include "map/field.h"
#include "map/field_type.h"
#include "map_helpers.h"
#include "math/line.h"
#include "memory_fast.h"
#include "monster.h"
#include "npc.h"
#include "npc_attitude_message.h"
#include "npc_class.h"
#include "numeric_interval.h"
#include "pimpl.h"
#include "player_helpers.h"
#include "recipe.h"
#include "state_helpers.h"
#include "text_snippets.h"
#include "type_id.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"

#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

class Creature;

TEST_CASE("hallucination_npcs_do_not_drop_inventory", "[npc][hallucination]") {
    clear_all_state();
    auto& here = get_map();

    const auto npc_pos = tripoint_bub_ms(60, 60, 0);
    npc& hallucination_npc = spawn_npc(npc_pos, "test_talker");
    hallucination_npc.hallucination = true;
    hallucination_npc.i_add(item::spawn("rock"));

    REQUIRE(here.i_at(npc_pos).empty());

    hallucination_npc.die(&get_avatar());

    CHECK(hallucination_npc.is_dead());
    CHECK(here.i_at(npc_pos).empty());
    CHECK_FALSE(get_avatar().has_item_with_id(itype_id("rock")));
}

TEST_CASE("hallucination_npcs_do_not_push_real_npcs", "[npc][hallucination]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));

    const auto hallucination_pos = tripoint_bub_ms(50, 50, 0);
    const auto bystander_pos = tripoint_bub_ms(51, 50, 0);
    npc& bystander = spawn_npc(bystander_pos, "test_talker");
    npc& hallucination_npc = spawn_npc(hallucination_pos, "test_talker");
    hallucination_npc.hallucination = true;
    REQUIRE(hallucination_npc.is_hallucination());
    REQUIRE(hallucination_npc.bub_pos() == hallucination_pos);
    REQUIRE(bystander.bub_pos() == bystander_pos);

    hallucination_npc.move_to(bystander_pos, true, nullptr);

    CHECK(hallucination_npc.bub_pos() == hallucination_pos);
    CHECK(bystander.bub_pos() == bystander_pos);
}

TEST_CASE("hallucination_npcs_do_not_board_real_vehicles", "[npc][hallucination]") {
    clear_all_state();
    auto& here = get_map();
    build_test_map(ter_id("t_pavement"));
    clear_vehicles();

    const auto npc_pos = tripoint_bub_ms(63, 59, 0);
    const auto seat_pos = tripoint_bub_ms(63, 60, 0);
    auto* veh_ptr = here.add_vehicle(vproto_id("bicycle_test"), seat_pos, 0_degrees, 0, 0);
    REQUIRE(veh_ptr != nullptr);
    REQUIRE(here.veh_at(seat_pos).part_with_feature(VPFLAG_BOARDABLE, true).has_value());

    npc& hallucination_npc = spawn_npc(npc_pos, "test_talker");
    hallucination_npc.hallucination = true;
    REQUIRE(hallucination_npc.is_hallucination());
    hallucination_npc.move_to(seat_pos, true, nullptr);

    CHECK(hallucination_npc.bub_pos() == seat_pos);
    CHECK_FALSE(hallucination_npc.in_vehicle);
    CHECK(veh_ptr->get_passenger(
              here.veh_at(seat_pos).part_with_feature(VPFLAG_BOARDABLE, true)->part_index())
          == nullptr);
}

static void on_load_test(npc& who, const time_duration& from, const time_duration& to) {
    calendar::turn = calendar::turn_zero + from;
    who.on_unload();
    calendar::turn = calendar::turn_zero + to;
    who.on_load();
}

static void test_needs(
    const npc& who, const numeric_interval<int>& kcal_lost, const numeric_interval<int>& thirst,
    const numeric_interval<int>& fatigue) {
    int kcal_below_max = who.max_stored_kcal() - who.get_stored_kcal();
    CHECK(kcal_below_max <= kcal_lost.max);
    CHECK(kcal_below_max >= kcal_lost.min);
    CHECK(who.get_thirst() <= thirst.max);
    CHECK(who.get_thirst() >= thirst.min);
    CHECK(who.get_fatigue() <= fatigue.max);
    CHECK(who.get_fatigue() >= fatigue.min);
}

static void create_model(npc& model_npc) {
    model_npc.randomize(NC_NONE);
    for (const trait_id& tr : model_npc.get_mutations()) { model_npc.unset_mutation(tr); }
    model_npc.set_stored_kcal(model_npc.max_stored_kcal());
    model_npc.set_thirst(0);
    model_npc.set_fatigue(0);
    model_npc.remove_effect(efftype_id("sleep"));
    // An ugly hack to prevent NPC falling asleep during testing due to massive fatigue
    model_npc.set_mutation(trait_id("WEB_WEAVER"));
}

static auto get_list_of_npcs(const std::string& title) -> std::string {

    std::ostringstream npc_list;
    npc_list << title << ":\n";
    for (const npc& n : g->all_npcs()) { npc_list << "  " << &n << ": " << n.name << '\n'; }
    return npc_list.str();
}

TEST_CASE("on_load-sane-values", "[.]") {
    clear_all_state();
    SECTION("Awake for 10 minutes, gaining hunger/thirst/fatigue") {
        npc test_npc;
        create_model(test_npc);
        const int five_min_ticks = 2;
        on_load_test(test_npc, 0_turns, 5_minutes * five_min_ticks);
        const int margin = 2;

        const numeric_interval<int>
            hunger(islot_comestible::kcal_per_nutr * five_min_ticks / 4, margin, margin);
        const numeric_interval<int> thirst(five_min_ticks / 4, margin, margin);
        const numeric_interval<int> fatigue(five_min_ticks, margin, margin);

        test_needs(test_npc, hunger, thirst, fatigue);
    }

    SECTION("Awake for 2 days, gaining hunger/thirst/fatigue") {
        npc test_npc;
        create_model(test_npc);
        const auto five_min_ticks = 2_days / 5_minutes;
        on_load_test(test_npc, 0_turns, 5_minutes * five_min_ticks);

        const int margin = 20;
        const numeric_interval<int>
            hunger(islot_comestible::kcal_per_nutr * five_min_ticks / 4, margin, margin);
        const numeric_interval<int> thirst(five_min_ticks / 4, margin, margin);
        const numeric_interval<int> fatigue(five_min_ticks, margin, margin);

        test_needs(test_npc, hunger, thirst, fatigue);
    }

    SECTION("Sleeping for 6 hours, gaining hunger/thirst (not testing fatigue due to lack of "
            "effects processing)") {
        npc test_npc;
        create_model(test_npc);
        test_npc.add_effect(efftype_id("sleep"), 6_hours);
        test_npc.set_fatigue(1000);
        const auto five_min_ticks = 6_hours / 5_minutes;
        /*
        // Fatigue regeneration starts at 1 per 5min, but linearly increases to 2 per 5min at 2
        hours or more const int expected_fatigue_change =
            ((1.0f + 2.0f) / 2.0f * 2_hours / 5_minutes ) +
            (2.0f * (6_hours - 2_hours) / 5_minutes);
        */
        on_load_test(test_npc, 0_turns, 5_minutes * five_min_ticks);

        const int margin = 10;
        const numeric_interval<int>
            hunger(islot_comestible::kcal_per_nutr * five_min_ticks / 8, margin, margin);
        const numeric_interval<int> thirst(five_min_ticks / 8, margin, margin);
        const numeric_interval<int> fatigue(test_npc.get_fatigue(), 0, 0);

        test_needs(test_npc, hunger, thirst, fatigue);
    }
}

TEST_CASE("on_load-similar-to-per-turn", "[.]") {
    clear_all_state();
    SECTION("Awake for 10 minutes, gaining hunger/thirst/fatigue") {
        npc on_load_npc;
        create_model(on_load_npc);
        npc iterated_npc;
        create_model(iterated_npc);
        const int five_min_ticks = 2;
        on_load_test(on_load_npc, 0_turns, 5_minutes * five_min_ticks);
        for (time_duration turn = 0_turns; turn < 5_minutes * five_min_ticks; turn += 1_turns) {
            iterated_npc.update_body(1_turns);
        }

        const int margin = 2;
        const numeric_interval<int>
            hunger(iterated_npc.max_stored_kcal() - iterated_npc.get_stored_kcal(), margin, margin);
        const numeric_interval<int> thirst(iterated_npc.get_thirst(), margin, margin);
        const numeric_interval<int> fatigue(iterated_npc.get_fatigue(), margin, margin);

        test_needs(on_load_npc, hunger, thirst, fatigue);
    }

    SECTION("Awake for 6 hours, gaining hunger/thirst/fatigue") {
        npc on_load_npc;
        create_model(on_load_npc);
        npc iterated_npc;
        create_model(on_load_npc);
        const auto five_min_ticks = 6_hours / 5_minutes;
        on_load_test(on_load_npc, 0_turns, 5_minutes * five_min_ticks);
        for (time_duration turn = 0_turns; turn < 5_minutes * five_min_ticks; turn += 1_turns) {
            iterated_npc.update_body(1_turns);
        }

        const int margin = 10;
        const numeric_interval<int>
            hunger(iterated_npc.max_stored_kcal() - iterated_npc.get_stored_kcal(), margin, margin);
        const numeric_interval<int> thirst(iterated_npc.get_thirst(), margin, margin);
        const numeric_interval<int> fatigue(iterated_npc.get_fatigue(), margin, margin);

        test_needs(on_load_npc, hunger, thirst, fatigue);
    }
}

TEST_CASE("snippet-tag-test") {
    clear_all_state();
    // Actually used tags
    static const std::set<std::string> npc_talk_tags = {{
        "<name_b>",     "<thirsty>",        "<swear!>",       "<sad>",          "<greet>",
        "<no>",         "<im_leaving_you>", "<ill_kill_you>", "<ill_die>",      "<wait>",
        "<no_faction>", "<name_g>",         "<keep_up>",      "<yawn>",         "<very>",
        "<okay>",       "<really>",         "<let_me_pass>",  "<done_mugging>", "<happy>",
        "<drop_it>",    "<swear>",          "<lets_talk>",    "<hands_up>",     "<move>",
        "<hungry>",     "<fuck_you>",
    }};

    for (const auto& tag : npc_talk_tags) {
        for (int i = 0; i < 100; i++) { CHECK(SNIPPET.random_from_category(tag).has_value()); }
    }

    // Special tags, those should have no replacements
    static const std::set<std::string> special_tags = {{"<yrwp>", "<mywp>", "<ammo>"}};

    for (const std::string& tag : special_tags) {
        for (int i = 0; i < 100; i++) { CHECK(!SNIPPET.random_from_category(tag).has_value()); }
    }
}

/* Test setup. Player should always be at top-left.
 *
 * U is the player, V is vehicle, # is wall, R is rubble & acid with NPC on it,
 * A is acid with NPC on it, W/M is vehicle & acid with (follower/non-follower) NPC on it,
 * B/C is acid with (follower/non-follower) NPC on it.
 */
constexpr int height = 5, width = 17;
constexpr char setup[height][width + 1] = {
    "U ###############", "V #R#AAA#W# # #C#", "  #A#A#A# #M#B# #",
    "  ###AAA#########", "    #####        ",
};

static void check_npc_movement(const tripoint_bub_ms& origin) {
    const efftype_id effect_bouldering("bouldering");

    INFO("Should not crash from infinite recursion");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            switch (setup[y][x]) {
                case 'A':
                case 'R':
                case 'W':
                case 'M':
                case 'B':
                case 'C':
                    tripoint_bub_ms p = origin + point_rel_ms(x, y);
                    npc* npc_ = g->critter_at<npc>(p);
                    REQUIRE(npc_ != nullptr);
                    npc_->move();
                    break;
            }
        }
    }

    INFO("NPC on acid should not acquire unstable footing status");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (setup[y][x] == 'A') {
                tripoint_bub_ms p = origin + point_rel_ms(x, y);
                npc* npc_ = g->critter_at<npc>(p);
                REQUIRE(npc_ != nullptr);
                CHECK(!npc_->has_effect(effect_bouldering));
            }
        }
    }

    INFO("NPC on rubbles should not lose unstable footing status");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (setup[y][x] == 'R') {
                tripoint_bub_ms p = origin + point_rel_ms(x, y);
                npc* npc_ = g->critter_at<npc>(p);
                REQUIRE(npc_ != nullptr);
                CHECK(npc_->has_effect(effect_bouldering));
            }
        }
    }

    INFO("NPC in vehicle should not escape from dangerous terrain");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            switch (setup[y][x]) {
                case 'W':
                case 'M':
                    CAPTURE(setup[y][x]);
                    tripoint_bub_ms p = origin + point_rel_ms(x, y);
                    npc* npc_ = g->critter_at<npc>(p);
                    CHECK(npc_ != nullptr);
                    break;
            }
        }
    }

    INFO("NPC not in vehicle should escape from dangerous terrain");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            switch (setup[y][x]) {
                case 'B':
                case 'C':
                    tripoint_bub_ms p = origin + point_rel_ms(x, y);
                    npc* npc_ = g->critter_at<npc>(p);
                    CHECK(npc_ == nullptr);
                    break;
            }
        }
    }
}

TEST_CASE("npc-movement") {
    clear_all_state();
    const ter_id t_reinforced_glass("t_reinforced_glass");
    const ter_id t_floor("t_floor");
    const furn_id f_rubble("f_rubble");
    const furn_id f_null("f_null");
    const vpart_id vpart_frame_vertical("frame_vertical");
    const vpart_id vpart_seat("seat");

    g->place_player(tripoint_bub_ms(60, 60, 0));

    Character& player_character = get_player_character();
    map& here = get_map();
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const char type = setup[y][x];
            const tripoint_bub_ms p = player_character.bub_pos() + point_rel_ms(x, y);
            // create walls
            if (type == '#') {
                here.ter_set(p, t_reinforced_glass);
            } else {
                here.ter_set(p, t_floor);
            }
            // spawn acid
            // a copy is needed because we will remove elements from it
            const field fs = here.field_at(p);
            for (const auto& f : fs) { here.remove_field(p, f.first); }
            if (type == 'A' || type == 'R' || type == 'W' || type == 'M' || type == 'B'
                || type == 'C') {

                here.add_field(p, fd_acid, 3);
            }
            // spawn rubbles
            if (type == 'R') {
                here.furn_set(p, f_rubble);
            } else {
                here.furn_set(p, f_null);
            }
            // create vehicles
            if (type == 'V' || type == 'W' || type == 'M') {
                vehicle* veh = here.add_vehicle(vproto_id("none"), p, 270_degrees, 0, 0);
                REQUIRE(veh != nullptr);
                veh->install_part(tripoint_mnt_veh::zero(), vpart_frame_vertical);
                veh->install_part(tripoint_mnt_veh::zero(), vpart_seat);
                here.add_vehicle_to_cache(veh);
            }
            // spawn npcs
            if (type == 'A' || type == 'R' || type == 'W' || type == 'M' || type == 'B'
                || type == 'C') {

                shared_ptr_fast<npc> npc_ = make_shared_fast<npc>();
                do {
                    npc_->randomize();
                    // Repeat until we get an NPC vulnerable to acid
                } while (npc_->is_immune_field(fd_acid));
                const auto remain = project_remain<coords::sm>(map_local_to_abs(here, p));
                npc_->spawn_at_precise(remain.quotient, remain.remainder_tripoint);
                // Set the shopkeep mission; this means that
                // the NPC deems themselves to be guarding and stops them
                // wandering off in search of distant ammo caches, etc.
                npc_->mission = NPC_MISSION_SHOPKEEP;
                // This prevents npcs occasionally teleporting away
                npc_->assign_activity(activity_id("ACT_MEDITATE"));
                // Sometimes they spawn with sledge hammers and bash down the walls
                npc_->remove_primary_weapon();
                ACTIVE_OVERMAP_BUFFER.insert_npc(npc_);
                g->load_npcs();
                npc_->set_attitude((type == 'M' || type == 'C') ? NPCATT_NULL : NPCATT_FOLLOW);
            }
        }
    }

    // check preconditions
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const char type = setup[y][x];
            const tripoint_bub_ms p = player_character.bub_pos() + point_rel_ms(x, y);
            if (type == '#') {
                REQUIRE(!here.passable(p));
            } else {
                REQUIRE(here.passable(p));
            }
            if (type == 'R') {
                REQUIRE(here.has_flag("UNSTABLE", p));
            } else {
                REQUIRE(!here.has_flag("UNSTABLE", p));
            }
            if (type == 'V' || type == 'W' || type == 'M') {
                REQUIRE(here.veh_at(p).part_with_feature(VPFLAG_BOARDABLE, true).has_value());
            } else {
                REQUIRE(!here.veh_at(p).part_with_feature(VPFLAG_BOARDABLE, true).has_value());
            }
            npc* npc_ = g->critter_at<npc>(p);
            if (type == 'A' || type == 'R' || type == 'W' || type == 'M' || type == 'B'
                || type == 'C') {

                REQUIRE(npc_ != nullptr);
                REQUIRE(npc_->is_dangerous_fields(here.field_at(p)));
            } else {
                REQUIRE(npc_ == nullptr);
            }
        }
    }

    SECTION("NPCs escape dangerous terrain by pushing other NPCs") {
        check_npc_movement(player_character.bub_pos());
    }

    SECTION("Player in vehicle & NPCs escaping dangerous terrain") {
        const auto origin = player_character.bub_pos();

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (setup[y][x] == 'V') {
                    g->place_player(player_character.bub_pos() + point_rel_ms(x, y));
                    break;
                }
            }
        }

        check_npc_movement(origin);
    }
}

TEST_CASE("control_npc_updates_positions_and_reality_bubble", "[npc][control]") {
    clear_all_state();

    avatar& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    npc& follower = spawn_npc(tripoint_bub_ms(10, 10, 0), "test_talker");
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    REQUIRE(follower.is_player_ally());
    const auto guard = control_npc_guard(follower);

    const auto previous_avatar_pos = you.abs_pos();
    const auto controlled_npc_pos = follower.abs_pos();
    const auto old_map_origin = get_map().get_abs_sub();
    REQUIRE(previous_avatar_pos != controlled_npc_pos);

    you.control_npc(follower);

    CHECK(you.abs_pos() == controlled_npc_pos);
    CHECK(follower.abs_pos() == previous_avatar_pos);
    CHECK(get_map().get_abs_sub() == player_reality_bubble_origin().xy());
    CHECK(get_map().get_abs_sub() != old_map_origin);
    CHECK(get_map().inbounds(you.bub_pos()));
}

/// A follower crafts, then the player takes control of the follower.
/// "Craft as last time" must start the craft as the player. The last craft of the old
/// avatar body, now in the follower object, must name the follower object as the crafter.
TEST_CASE("rebinds_the_last_craft_crafter_on_control_npc", "[npc][control][crafting]") {
    clear_all_state();

    auto& you = get_avatar();
    auto& follower = spawn_npc(you.bub_pos() + point_east, "test_talker");
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    *follower.last_craft = craft_command(&recipe_id("brew_rum").obj(), 1, false, &follower);
    const auto guard = control_npc_guard(follower);

    you.control_npc(follower);

    CHECK(you.last_craft->get_crafter() == &you);
    CHECK(follower.last_craft->get_crafter() == &follower);
}

/// Checks that a hostile NPC targets a visible player and drops an invisible one.
/// A thug with NPCATT_KILL stands next to the player and must target the player.
/// Then the player gets the DEBUG_CLOAK trait and is invisible.
/// The thug must not target the player.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/3773
TEST_CASE("npc_can_target_player") {
    clear_all_state();
    // Set to daytime for visibiliity
    calendar::turn = calendar::turn_zero + 12_hours;

    g->faction_manager_ptr->create_if_needed();

    g->place_player(tripoint_bub_ms::zero());

    clear_npcs();
    clear_creatures();

    Character& player_character = get_player_character();
    npc& hostile = spawn_npc(player_character.bub_pos() + point_south, "thug");
    REQUIRE(rl_dist(player_character.bub_pos(), hostile.bub_pos()) <= 1);
    hostile.set_attitude(NPCATT_KILL);
    hostile.name = "Enemy NPC";

    INFO(get_list_of_npcs("NPCs after spawning one"));

    hostile.regen_ai_cache();
    REQUIRE(hostile.current_target() != nullptr);
    CHECK(hostile.current_target() == static_cast<Creature*>(&player_character));

    player_character.set_mutation(trait_id("DEBUG_CLOAK"));
    hostile.regen_ai_cache();
    CHECK(hostile.current_target() != static_cast<Creature*>(&player_character));
}

TEST_CASE("npc_move_through_vehicle_holes") {
    clear_all_state();
    map& here = get_map();
    g->place_player(tripoint_bub_ms(65, 55, 0));
    tripoint_bub_ms origin(60, 60, 0);

    get_map().add_vehicle(vproto_id("apc"), origin, -45_degrees, 0, 0);
    get_map().build_map_cache(0);

    tripoint_bub_ms mon_origin = origin + tripoint_rel_ms(-2, 1, 0);

    shared_ptr_fast<npc> npc_ = make_shared_fast<npc>();
    npc_->randomize();
    const auto remain = project_remain<coords::sm>(map_local_to_abs(here, mon_origin));
    npc_->spawn_at_precise(remain.quotient, remain.remainder_tripoint);

    ACTIVE_OVERMAP_BUFFER.insert_npc(npc_);
    g->load_npcs();

    npc_->move_to(mon_origin + tripoint_north_west, true, nullptr);

    const npc* m = g->critter_at<npc>(mon_origin);
    CHECK(m != nullptr);

    const npc* m2 = g->critter_at<npc>(mon_origin + tripoint_north_west);
    CHECK(m2 == nullptr);
}

TEST_CASE("random npc spawn chance") {
    CHECK(npc_overmap::spawn_chance_in_hour(0, 1.0) == Approx(1.0 / 24.0));
    CHECK(npc_overmap::spawn_chance_in_hour(0, 100.0) == 1.0);

    static constexpr int days_in_year = 14 * 4;
    CHECK(npc_overmap::spawn_chance_in_hour(days_in_year, 1.0) == Approx(1.0 / 24.0));

    CHECK(npc_overmap::spawn_chance_in_hour(2 * days_in_year, 1.0) == Approx(0.5 / 24.0));
    CHECK(npc_overmap::spawn_chance_in_hour(4 * days_in_year, 1.0) == Approx(0.25 / 24.0));
    CHECK(npc_overmap::spawn_chance_in_hour(8 * days_in_year, 1.0) == Approx(0.125 / 24.0));
}

TEST_CASE("shows_no_attitude_change_for_npc_activity", "[npc][attitude]") {
    const auto npc_ = npc();
    const auto change = [&](npc_attitude from, npc_attitude to, npc_attitude before_activity) {
        return visible_attitude_change(
            npc_, {.from = from, .to = to, .before_activity = before_activity});
    };

    SECTION("hostile NPC starts and stops an activity") {
        CHECK_FALSE(change(NPCATT_KILL, NPCATT_ACTIVITY, NPCATT_NULL));
        CHECK_FALSE(change(NPCATT_ACTIVITY, NPCATT_KILL, NPCATT_KILL));
    }

    SECTION("follower gets angry during an activity") {
        const auto angry = change(NPCATT_ACTIVITY, NPCATT_KILL, NPCATT_FOLLOW);
        REQUIRE(angry);
        CHECK(angry->from == attitude_group::friendly);
        CHECK(angry->to == attitude_group::hostile);
    }

    SECTION("attitude change without an activity") {
        const auto calm = change(NPCATT_KILL, NPCATT_NULL, NPCATT_NULL);
        REQUIRE(calm);
        CHECK(calm->from == attitude_group::hostile);
        CHECK(calm->to == attitude_group::neutral);
    }
}

TEST_CASE("calm_npc_reassesses_danger_every_5_turns_in_activity_skip", "[npc]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    g->faction_manager_ptr->create_if_needed();
    clear_npcs();
    clear_creatures();
    auto& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    set_time(calendar::turn_zero + 12_hours + 1_turns);
    auto& npc_ = spawn_npc(you.bub_pos() + point(5, 0), "test_talker");
    npc_.set_attitude(NPCATT_NULL);
    npc_.regen_ai_cache();
    REQUIRE(npc_.current_target() == nullptr);

    const auto skip_state = restore_on_out_of_scope<bool>(you.in_skip_state);
    you.in_skip_state = true;
    auto& zombie = spawn_test_monster("mon_zombie", npc_.bub_pos() + point(2, 0));
    npc_.move();
    CHECK(npc_.current_target() == nullptr);

    set_time(calendar::turn_zero + 12_hours + 5_turns);
    npc_.move();
    CHECK(npc_.current_target() == static_cast<Creature*>(&zombie));
}

/// Checks that a calm NPC still reassesses danger in a 10-turn tick (TIME_ACTION_SCALE below 100%).
/// The tick ends on turn 12 h + 13, which is not a multiple of 5, but it covers turns 12 h + 5 and
/// 12 h + 10. So the NPC must see the zombie that appears next to it.
TEST_CASE("calm_npc_reassesses_danger_in_a_multi_turn_tick_in_activity_skip", "[npc]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    g->faction_manager_ptr->create_if_needed();
    clear_npcs();
    clear_creatures();
    auto& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    set_time(calendar::turn_zero + 12_hours + 3_turns);
    auto& npc_ = spawn_npc(you.bub_pos() + point(5, 0), "test_talker");
    npc_.set_attitude(NPCATT_NULL);
    npc_.regen_ai_cache();
    REQUIRE(npc_.current_target() == nullptr);

    const auto skip_state = restore_on_out_of_scope<bool>(you.in_skip_state);
    you.in_skip_state = true;
    auto& zombie = spawn_test_monster("mon_zombie", npc_.bub_pos() + point(2, 0));
    const auto tick_scope = action_time_scale::scoped_calendar_turns_this_tick(10);
    set_time(calendar::turn_zero + 12_hours + 13_turns);
    npc_.move();
    CHECK(npc_.current_target() == static_cast<Creature*>(&zombie));
}

/// A chain link fence has no roof, so NPC followers must be able to climb it. The climb
/// used to check for support above the fence, and the fence itself counts as support.
/// A roof over the fence must still block the climb.
TEST_CASE("npc_climbs_fence_without_roof", "[npc]") {
    clear_all_state();
    move_player_out_of_the_way();
    auto& here = get_map();
    build_test_map(ter_id("t_dirt"));
    const auto fence = tripoint_bub_ms(60, 60, 0);
    here.ter_set(fence, ter_id("t_chainfence"));
    const auto roofed = GENERATE(false, true);
    if (roofed) { here.ter_set(fence + tripoint_above, ter_id("t_strong_roof")); }
    here.build_map_cache(0);

    auto& npc_ = spawn_npc(fence + tripoint_west, "test_talker");
    npc_.dex_max = 12;
    npc_.reset_stats();
    for (int i = 0; i < 20 && npc_.bub_pos() != fence; i++) {
        npc_.set_moves(100);
        npc_.move_to(fence, true, nullptr);
    }
    CHECK((npc_.bub_pos() == fence) == !roofed);
}
/// Checks that a follower pulps a zombie corpse 6 tiles from the player in 30 turns (issue #193).
/// If the follower looks for corpses on only one turn in three, it walks back to the player on the
/// other turns. Then it walks back and forth and pulps almost nothing. The follower starts next to
/// the player.
TEST_CASE("follower_finishes_pulping_a_corpse_away_from_the_player", "[npc]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    g->faction_manager_ptr->create_if_needed();
    auto& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    set_time(calendar::turn_zero + 12_hours);
    auto& follower = spawn_npc(you.bub_pos() + point_east, "test_talker");
    // Clear random traits, because a near-sighted follower cannot see the corpse
    clear_character(follower);
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    REQUIRE(follower.rules.has_flag(ally_rule::allow_pulp));
    const auto corpse_pos = you.bub_pos() + point(6, 0);
    get_map().add_item(corpse_pos, item::make_corpse(mtype_id("mon_zombie")));
    auto& corpse = get_map().i_at(corpse_pos).only_item();
    REQUIRE(corpse.can_revive());
    g->m.build_map_cache(0);
    REQUIRE(follower.sees(corpse_pos));

    for (auto turn = 0; turn < 30 && corpse.can_revive(); ++turn) {
        follower.set_moves(100);
        follower.move();
        calendar::turn += 1_turns;
    }
    CAPTURE(follower.bub_pos());
    CHECK_FALSE(corpse.can_revive());
}
TEST_CASE("follower_stops_pulping_after_the_player_leaves", "[npc]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    g->faction_manager_ptr->create_if_needed();
    auto& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    set_time(calendar::turn_zero + 12_hours);
    auto& follower = spawn_npc(you.bub_pos() + point_east, "test_talker");
    clear_character(follower);
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    auto& here = get_map();
    const auto first_pos = you.bub_pos() + point(4, 0);
    const auto second_pos = you.bub_pos() + point(5, 0);
    here.add_item(first_pos, item::make_corpse(mtype_id("mon_zombie")));
    here.add_item(second_pos, item::make_corpse(mtype_id("mon_zombie")));
    const auto first_abs = map_local_to_abs(here, first_pos);
    const auto second_abs = map_local_to_abs(here, second_pos);
    g->m.build_map_cache(0);
    REQUIRE(follower.sees(first_pos));

    const auto is_damaged = [&](const tripoint_abs_ms& pos) {
        for (item* it : here.i_at(abs_to_bub(pos))) {
            if (it->damage() > 0) { return true; }
        }
        return false;
    };
    auto pulping_started = false;
    for (auto turn = 0; turn < 100 && !pulping_started; ++turn) {
        follower.set_moves(100);
        follower.move();
        calendar::turn += 1_turns;
        pulping_started = is_damaged(first_abs) || is_damaged(second_abs);
    }
    REQUIRE(pulping_started);

    you.setpos(map_local_to_abs(here, tripoint_bub_ms(20, 20, 0)));
    for (auto turn = 0; turn < 200; ++turn) {
        follower.set_moves(100);
        follower.move();
        calendar::turn += 1_turns;
    }

    const auto still_revives = [&](const tripoint_abs_ms& pos) {
        for (item* it : here.i_at(abs_to_bub(pos))) {
            if (it->can_revive()) { return true; }
        }
        return false;
    };
    const auto revivable =
        static_cast<int>(still_revives(first_abs)) + static_cast<int>(still_revives(second_abs));
    CAPTURE(follower.abs_pos());
    CAPTURE(you.abs_pos());
    CHECK(revivable == 1);
    CHECK(rl_dist(follower.bub_pos(), you.bub_pos()) <= 6);
}
TEST_CASE("follower_pulp_leash_limits_corpse_distance", "[npc]") {
    clear_all_state();
    build_test_map(ter_id("t_floor"));
    g->faction_manager_ptr->create_if_needed();
    auto& you = get_avatar();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    set_time(calendar::turn_zero + 12_hours);
    auto& follower = spawn_npc(you.bub_pos() + point_east, "test_talker");
    clear_character(follower);
    follower.set_fac(faction_id("your_followers"));
    follower.set_attitude(NPCATT_FOLLOW);
    REQUIRE(follower.rules.has_flag(ally_rule::allow_pulp));
    const auto corpse_pos = you.bub_pos() + point(6, 0);
    get_map().add_item(corpse_pos, item::make_corpse(mtype_id("mon_zombie")));
    g->m.build_map_cache(0);

    follower.setpos(you.bub_pos() + point(-10, 0));
    CHECK_FALSE(follower.find_corpse_to_pulp());

    follower.setpos(corpse_pos - point(5, 0));
    CHECK(follower.find_corpse_to_pulp());
}
