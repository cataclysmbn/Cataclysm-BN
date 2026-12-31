#include "../src/map/map.h"
#include "../src/map/mapdata.h"
#include "../src/map/submap.h"
#include "../src/map/submap_load_manager.h"
#include "action.h"
#include "avatar.h"
#include "avatar_action.h"
#include "cached_options.h"
#include "calendar.h"
#include "cata_utility.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "computer.h"
#include "construction_partial.h"
#include "coordinates.h"
#include "cursesdef.h"
#include "data_vars.h"
#include "debug.h"
#include "enums.h"
#include "game.h"
#include "game/bodypart.h"
#include "game_constants.h"
#include "iexamine.h"
#include "init.h"
#include "item.h"
#include "iuse_actor.h"
#include "map/field.h"
#include "map/field_type.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap_fields.h"
#include "map_helpers.h"
#include "mapgen/mapgen_async.h"
#include "mapgen/mapgen_constructor.h"
#include "mapgen/mapgendata.h"
#include "math/point.h"
#include "math/rng_scope.h"
#include "messages.h"
#include "monster.h"
#include "npc.h"
#include "options.h"
#include "options_helpers.h"
#include "output.h"
#include "overmap/om_direction.h"
#include "overmap/overmapbuffer.h"
#include "overmap/overmapbuffer_registry.h"
#include "player_activity.h"
#include "player_helpers.h"
#include "projectile.h"
#include "rng.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"
#include "vehicle/vehicle.h"

#include <algorithm>
#include <memory>
#include <ranges>
#include <vector>

namespace {

const auto effect_blind = efftype_id("blind");

static const auto effect_in_pit = efftype_id("in_pit");
static const auto effect_bleed = efftype_id("bleed");
static const auto effect_downed = efftype_id("downed");
static const auto skill_dodge = skill_id("dodge");

auto burden_jumping_player(avatar& you, const float burden_proportion) -> void {
    const auto target_weight_grams = static_cast<int>(
        you.weight_capacity() * burden_proportion / 1_gram);
    const auto current_weight_grams = static_cast<int>(you.weight_carried() / 1_gram);
    const auto weight_to_add = std::max(0, target_weight_grams - current_weight_grams);
    if (weight_to_add > 0) {
        you.i_add(item::spawn("test_platinum_bit", calendar::turn, weight_to_add));
    }
}

auto reset_jumping_player(player& you, const tripoint_bub_ms& origin, const int dexterity) -> void {
    clear_character(you, false);
    you.setpos(origin);
    you.str_cur = 8;
    you.dex_cur = dexterity;
    you.moves = 1000;
}

auto spawn_window_jump_npc(const tripoint_bub_ms& origin, const int dexterity) -> npc& {
    g->place_player(origin + tripoint_rel_ms::south());
    auto& jumper = spawn_npc(origin, "test_talker");
    reset_jumping_player(jumper, origin, dexterity);
    return jumper;
}

struct adjacent_pit_move {
    tripoint_bub_ms origin;
    tripoint_bub_ms destination;
};

auto setup_adjacent_pit_move(const ter_id& origin_terrain, const ter_id& destination_terrain)
    -> adjacent_pit_move {
    clear_all_state();
    auto& here = get_map();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto destination = origin + tripoint_rel_ms::east();

    g->place_player(origin);
    here.ter_set(origin, origin_terrain);
    here.ter_set(destination, destination_terrain);
    g->u.add_known_trap(origin, here.tr_at(origin));
    g->u.add_known_trap(destination, here.tr_at(destination));
    g->u.add_effect(effect_in_pit, 1_turns, bodypart_str_id::NULL_ID());
    g->u.str_cur = 0;
    g->u.dex_cur = 0;
    g->u.set_skill_level(skill_dodge, 0);
    g->u.moves = 1000;

    return {.origin = origin, .destination = destination};
}

auto setup_adjacent_pit_move(const ter_id& terrain) -> adjacent_pit_move {
    return setup_adjacent_pit_move(terrain, terrain);
}

auto add_absolute_test_submap(mapbuffer& buffer, const tripoint_abs_sm& pos, const ter_id& terrain)
    -> submap* {
    auto sm = std::make_unique<submap>(pos, buffer.get_dimension_id());
    sm->set_all_ter(terrain);
    REQUIRE(buffer.add_submap(pos, sm));
    return buffer.lookup_submap_in_memory(pos);
}

auto mapgen_item_count_in_radius(
    mapgen_constructor& tm, const point_omt_ms& center, const size_t radius) -> size_t {
    auto result = size_t{0};
    for (const auto& candidate : tm.points_in_radius(center, radius)) {
        result += tm.i_at(candidate).size();
    }
    return result;
}

auto count_field_tiles_in_radius(
    map& here, const tripoint_bub_ms& center, const size_t radius, const field_type_id& field_id)
    -> int {
    auto result = 0;
    for (const auto& pos : here.points_in_radius(center, radius)) {
        result += here.get_field(pos, field_id) != nullptr ? 1 : 0;
    }
    return result;
}

auto total_field_intensity_in_radius(
    map& here, const tripoint_bub_ms& center, const size_t radius, const field_type_id& field_id)
    -> int {
    auto result = 0;
    for (const auto& pos : here.points_in_radius(center, radius)) {
        if (const auto* field = here.get_field(pos, field_id)) {
            result += field->get_field_intensity();
        }
    }
    return result;
}

} // namespace

TEST_CASE("mapgen_water_fixtures_are_already_plumbed", "[mapgen][fluid_grid][regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([] { clear_all_state(); });
    auto& buffer = MAPBUFFER_REGISTRY.get(mapbuffer_registry::primary_dimension_id());
    auto tm = mapgen_constructor(buffer);
    tm.reset_scratch_omt(
        tripoint_abs_omt(11, 13, 0), ter_id("t_floor"), furn_id("f_null"), trap_id("tr_null"));
    const auto target = point_omt_ms(SEEX, SEEY);
    const auto furniture = furn_id(GENERATE("f_sink", "f_shower", "f_bathtub"));
    REQUIRE(tm.furn_set(target, furniture));
    auto* vars = tm.furn_vars(target);
    REQUIRE(vars != nullptr);
    CHECK(vars->get("fluid_grid_assigned_liquid", "") == "water_clean");

    // Reapplying the same furniture must preserve an explicitly changed assignment.
    vars->set("fluid_grid_assigned_liquid", "water");
    CHECK_FALSE(tm.furn_set(target, furniture));
    CHECK(vars->get("fluid_grid_assigned_liquid", "") == "water");
}

TEST_CASE("mapgen_items_stay_on_sealed_container_tiles", "[mapgen][item][regression]") {
    clear_all_state();
    auto& buffer = MAPBUFFER_REGISTRY.get(mapbuffer_registry::primary_dimension_id());
    auto tm = mapgen_constructor(buffer);
    const auto target = point_omt_ms(SEEX, SEEY);
    const auto furniture_id = furn_id(GENERATE("f_vending_c", "f_crate_c"));
    tm.reset_scratch_omt(
        tripoint_abs_omt(11, 13, 0), ter_id("t_floor"), furn_id("f_null"), trap_id("tr_null"));
    tm.furn_set(target, furniture_id);
    REQUIRE(tm.has_flag("SEALED", target));
    REQUIRE(tm.has_flag("CONTAINER", target));

    SECTION("mapgen spawn_item places the item on the sealed target tile") {
        const auto item_id = itype_id("sheet_metal");

        tm.spawn_item(target, item_id);

        auto target_items = tm.i_at(target);
        REQUIRE(target_items.size() == 1);
        CHECK(target_items.only_item().typeId() == item_id);
        CHECK(mapgen_item_count_in_radius(tm, target, 2) == 1);
    }

    SECTION("mapgen add_item_or_charges merges charges on the sealed target tile") {
        const auto item_id = itype_id("nail");
        auto first_stack = item::spawn(item_id);
        first_stack->charges = 10;
        CHECK_FALSE(tm.add_item_or_charges(target, std::move(first_stack)));
        auto second_stack = item::spawn(item_id);
        second_stack->charges = 15;
        CHECK_FALSE(tm.add_item_or_charges(target, std::move(second_stack)));

        auto target_items = tm.i_at(target);
        REQUIRE(target_items.size() == 1);
        const auto& stacked_item = target_items.only_item();
        CHECK(stacked_item.typeId() == item_id);
        CHECK(stacked_item.charges == 25);
        CHECK(mapgen_item_count_in_radius(tm, target, 2) == 1);
    }
}

TEST_CASE("moving_between_adjacent_pit_traps") {
    SECTION("regular pit movement skips warning, escape check, and repeated damage") {
        const auto positions = setup_adjacent_pit_move(ter_id("t_pit"));
        const auto hp_before = g->u.get_hp();

        CHECK(g->get_dangerous_tile(positions.destination).empty());
        REQUIRE(avatar_action::move(g->u, get_map(), tripoint_rel_ms::east()));

        CHECK(g->u.bub_pos() == positions.destination);
        CHECK(g->u.get_hp() == hp_before);
        CHECK(g->u.has_effect(effect_in_pit));
    }

    SECTION("same spiked pit movement skips only the escape check") {
        const auto positions = setup_adjacent_pit_move(ter_id("t_pit_spiked"));
        const auto dangerous_prompt = override_option("DANGEROUS_TERRAIN_WARNING_PROMPT", "IGNORE");
        const auto hp_before = g->u.get_hp();

        CHECK_FALSE(g->get_dangerous_tile(positions.destination).empty());
        REQUIRE(avatar_action::move(g->u, get_map(), tripoint_rel_ms::east()));

        CHECK(g->u.bub_pos() == positions.destination);
        CHECK(g->u.get_hp() < hp_before);
    }

    SECTION("same glass pit movement skips only the escape check") {
        const auto positions = setup_adjacent_pit_move(ter_id("t_pit_glass"));
        const auto dangerous_prompt = override_option("DANGEROUS_TERRAIN_WARNING_PROMPT", "IGNORE");
        const auto hp_before = g->u.get_hp();

        CHECK_FALSE(g->get_dangerous_tile(positions.destination).empty());
        REQUIRE(avatar_action::move(g->u, get_map(), tripoint_rel_ms::east()));

        CHECK(g->u.bub_pos() == positions.destination);
        CHECK(g->u.get_hp() < hp_before);
    }

    SECTION("glass pit to regular pit skips warning, escape check, and repeated damage") {
        const auto positions = setup_adjacent_pit_move(ter_id("t_pit_glass"), ter_id("t_pit"));
        const auto hp_before = g->u.get_hp();

        CHECK(g->get_dangerous_tile(positions.destination).empty());
        REQUIRE(avatar_action::move(g->u, get_map(), tripoint_rel_ms::east()));

        CHECK(g->u.bub_pos() == positions.destination);
        CHECK(g->u.get_hp() == hp_before);
        CHECK(g->u.has_effect(effect_in_pit));
    }

    SECTION("different pit trap movement remains dangerous") {
        const auto positions = setup_adjacent_pit_move(ter_id("t_pit"));
        auto& here = get_map();
        here.ter_set(positions.destination, ter_id("t_pit_spiked"));
        g->u.add_known_trap(positions.destination, here.tr_at(positions.destination));

        CHECK_FALSE(g->get_dangerous_tile(positions.destination).empty());
    }
}

TEST_CASE("moving through a sharp window frame can cause bleeding") {
    clear_all_state();

    auto& here = get_map();
    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto destination = origin + tripoint_rel_ms::east();
    const auto dangerous_prompt = override_option("DANGEROUS_TERRAIN_WARNING_PROMPT", "IGNORE");
    here.ter_set(origin, ter_id("t_floor"));
    here.furn_set(origin, furn_id("f_null"));
    here.ter_set(destination, ter_id("t_window_frame"));
    here.furn_set(destination, furn_id("f_null"));

    auto started_bleeding = false;
    for (const auto attempt : std::views::iota(0, 64)) {
        (void)attempt;
        reset_jumping_player(g->u, origin, 2);

        REQUIRE(g->walk_move(destination, false));
        if (g->u.has_effect(effect_bleed)) {
            started_bleeding = true;
            break;
        }
    }

    CHECK(started_bleeding);
}

TEST_CASE("jump_over_tile_is_generic_but_reuses_ledge_landing_rules", "[map][movement][jump]") {
    clear_all_state();

    auto& here = get_map();
    const auto origin = tripoint_bub_ms(60, 60, 1);
    const auto middle = origin + tripoint_rel_ms::east();
    const auto landing = middle + tripoint_rel_ms::east();
    const auto landing_below = landing + tripoint_rel_ms::below();
    for (const auto& pos : here.points_in_radius(origin, 2)) {
        here.ter_set(pos, ter_id("t_floor"));
        here.furn_set(pos, furn_id("f_null"));
        const auto below = pos + tripoint_rel_ms::below();
        here.ter_set(below, ter_id("t_floor"));
        here.furn_set(below, furn_id("f_null"));
    }

    g->place_player(origin);
    g->u.str_cur = 8;
    g->u.moves = 1000;

    SECTION("can jump across clear adjacent ground") {
        const auto moves_before = g->u.moves;
        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
        CHECK(g->u.moves < moves_before);
    }

    SECTION("can jump over a low obstacle") {
        here.ter_set(middle, ter_id("t_railing"));

        const auto moves_before = g->u.moves;
        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
        CHECK(g->u.moves < moves_before);
    }

    SECTION("can jump into open air and immediately resolve the ledge fall") {
        const auto dangerous_prompt = override_option("DANGEROUS_TERRAIN_WARNING_PROMPT", "IGNORE");
        here.ter_set(landing, ter_id("t_open_air"));
        const auto moves_before = g->u.moves;
        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing_below);
        CHECK(g->u.moves < moves_before);
    }

    SECTION("cannot jump over impassable furniture") {
        here.furn_set(middle, furn_id("f_bookcase"));

        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }

    SECTION("can jump over CLIMB_SIMPLE furniture") {
        here.furn_set(middle, furn_id("f_barricade_road"));

        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
    }

    SECTION("cannot jump through walls") {
        here.ter_set(middle, ter_id("t_wall"));

        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }

    SECTION("cannot jump through trees") {
        here.ter_set(middle, ter_id("t_tree"));

        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }

    SECTION("can jump through a closed window and bash it out") {
        here.ter_set(middle, ter_id("t_window"));
        auto& jumper = spawn_window_jump_npc(origin, 8);

        CHECK(iexamine::can_jump_over_tile(jumper, middle));
        REQUIRE(iexamine::jump_over_tile(jumper, middle));
        CHECK(jumper.bub_pos() == landing);
        CHECK(here.ter(middle) == ter_id("t_window_frame"));
    }

    SECTION("cannot jump through reinforced boarded windows") {
        here.ter_set(middle, ter_id("t_window_reinforced"));
        reset_jumping_player(g->u, origin, 20);

        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }

    SECTION("jumping through a closed window can cut exposed body parts") {
        auto& jumper = spawn_window_jump_npc(origin, 2);
        auto took_damage = false;
        for (const auto attempt : std::views::iota(0, 16)) {
            (void)attempt;
            here.ter_set(middle, ter_id("t_window"));
            reset_jumping_player(jumper, origin, 2);

            const auto hp_before = jumper.get_hp();
            CHECK(iexamine::can_jump_over_tile(jumper, middle));
            REQUIRE(iexamine::jump_over_tile(jumper, middle));
            if (jumper.get_hp() < hp_before) {
                took_damage = true;
                break;
            }
        }

        CHECK(took_damage);
    }

    SECTION("jumping over sharp terrain can cut exposed body parts") {
        auto took_damage = false;
        for (const auto attempt : std::views::iota(0, 16)) {
            (void)attempt;
            here.ter_set(middle, ter_id("t_fence_barbed"));
            reset_jumping_player(g->u, origin, 2);

            const auto hp_before = g->u.get_hp();
            CHECK(iexamine::can_jump_over_tile(g->u, middle));
            REQUIRE(iexamine::jump_over_tile(g->u, middle));
            if (g->u.get_hp() < hp_before) {
                took_damage = true;
                break;
            }
        }

        CHECK(took_damage);
    }

    SECTION("jumping over sharp terrain can cause bleeding") {
        auto started_bleeding = false;
        for (const auto attempt : std::views::iota(0, 32)) {
            (void)attempt;
            here.ter_set(middle, ter_id("t_fence_barbed"));
            reset_jumping_player(g->u, origin, 2);

            CHECK(iexamine::can_jump_over_tile(g->u, middle));
            REQUIRE(iexamine::jump_over_tile(g->u, middle));
            if (g->u.has_effect(effect_bleed)) {
                started_bleeding = true;
                break;
            }
        }

        CHECK(started_bleeding);
    }

    SECTION("jumping through a closed window with only hands exposed damages an arm") {
        auto& jumper = spawn_window_jump_npc(origin, 2);
        auto took_arm_damage = false;
        for (const auto attempt : std::views::iota(0, 16)) {
            (void)attempt;
            here.ter_set(middle, ter_id("t_window"));
            reset_jumping_player(jumper, origin, 2);
            REQUIRE_FALSE(jumper.wear_item(item::spawn("longshirt"), false));
            REQUIRE_FALSE(jumper.wear_item(item::spawn("jeans"), false));

            const auto arm_hp_before =
                jumper.get_part_hp_cur(bodypart_id("arm_l"))
                + jumper.get_part_hp_cur(bodypart_id("arm_r"));
            CHECK(iexamine::can_jump_over_tile(jumper, middle));
            REQUIRE(iexamine::jump_over_tile(jumper, middle));
            const auto arm_hp_after =
                jumper.get_part_hp_cur(bodypart_id("arm_l"))
                + jumper.get_part_hp_cur(bodypart_id("arm_r"));
            if (arm_hp_after < arm_hp_before) {
                took_arm_damage = true;
                break;
            }
        }

        CHECK(took_arm_damage);
    }

    SECTION("can trip and end up downed when jumping over furniture") {
        here.furn_set(middle, furn_id("f_chair"));
        g->u.dex_cur = 1;
        const auto limb_hp_before =
            g->u.get_part_hp_cur(bodypart_id("arm_l")) + g->u.get_part_hp_cur(bodypart_id("arm_r"))
            + g->u.get_part_hp_cur(bodypart_id("leg_l"))
            + g->u.get_part_hp_cur(bodypart_id("leg_r"));

        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
        CHECK(g->u.has_effect(effect_downed));
        const auto limb_hp_after =
            g->u.get_part_hp_cur(bodypart_id("arm_l")) + g->u.get_part_hp_cur(bodypart_id("arm_r"))
            + g->u.get_part_hp_cur(bodypart_id("leg_l"))
            + g->u.get_part_hp_cur(bodypart_id("leg_r"));
        CHECK(limb_hp_after < limb_hp_before);
        const auto downed_duration = g->u.get_effect(effect_downed).get_duration();
        CHECK(downed_duration >= 2_turns);
        CHECK(downed_duration <= 3_turns);
    }

    SECTION("cannot jump over creatures our size or larger") {
        here.ter_set(middle, ter_id("t_floor"));
        auto& blocking_creature = spawn_test_monster("mon_zombie", middle);
        REQUIRE(blocking_creature.get_size() >= g->u.get_size());

        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }

    SECTION("can jump over creatures smaller than us") {
        here.ter_set(middle, ter_id("t_floor"));
        auto& blocking_creature = spawn_test_monster("mon_dog", middle);
        REQUIRE(blocking_creature.get_size() < g->u.get_size());

        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
    }

    SECTION("can jump while carrying more than a quarter of capacity") {
        burden_jumping_player(g->u, 0.3f);

        CHECK(iexamine::can_jump_over_tile(g->u, middle));
        REQUIRE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == landing);
    }

    SECTION("jumping burns stamina and heavier carried loads burn more") {
        struct jump_stamina_result {
            int actual_burn;
            int expected_burn;
        };

        const auto jump_stamina_burn = [&](const float burden_proportion) {
            clear_character(g->u, false);
            g->u.setpos(origin);
            g->u.str_cur = 8;
            g->u.moves = 1000;
            g->u.set_stamina(g->u.get_stamina_max());
            burden_jumping_player(g->u, burden_proportion);

            const auto move_cost = g->u.run_cost(200);
            const auto base_stamina_burn = divide_round_up(
                get_option<int>("PLAYER_BASE_STAMINA_BURN_RATE") * move_cost * 14, 100);
            const auto carried_weight_grams = units::to_gram(g->u.weight_carried());
            const auto carry_capacity_grams = units::to_gram(
                std::max(g->u.weight_capacity(), 1_gram));
            const auto carried_weight_percentage = std::
                clamp(static_cast<int>(carried_weight_grams * 100 / carry_capacity_grams), 0, 100);
            const auto stamina_before = g->u.get_stamina();
            CHECK(iexamine::can_jump_over_tile(g->u, middle));
            REQUIRE(iexamine::jump_over_tile(g->u, middle));
            return jump_stamina_result{
                .actual_burn = stamina_before - g->u.get_stamina(),
                .expected_burn =
                    divide_round_up(base_stamina_burn * (100 + carried_weight_percentage), 100),
            };
        };

        const auto unburdened_burn = jump_stamina_burn(0.0f);
        const auto burdened_burn = jump_stamina_burn(0.2f);

        CHECK(unburdened_burn.actual_burn == unburdened_burn.expected_burn);
        CHECK(burdened_burn.actual_burn == burdened_burn.expected_burn);
        CHECK(unburdened_burn.actual_burn > 0);
        CHECK(burdened_burn.actual_burn > unburdened_burn.actual_burn);
    }

    SECTION("cannot start when too weak to jump") {
        g->u.str_max = 3;
        g->u.set_str_bonus(0);
        g->u.str_cur = g->u.get_str();

        CHECK_FALSE(iexamine::can_start_jump_over_tile(g->u));
    }

    SECTION("cannot start when stamina is below the jump cost") {
        const auto move_cost = g->u.run_cost(200);
        const auto required_stamina =
            divide_round_up(get_option<int>("PLAYER_BASE_STAMINA_BURN_RATE") * move_cost * 14, 100);
        REQUIRE(required_stamina > 0);
        g->u.set_stamina(required_stamina - 1);

        CHECK_FALSE(iexamine::can_start_jump_over_tile(g->u));
        CHECK_FALSE(iexamine::can_jump_over_tile(g->u, middle));
        CHECK_FALSE(iexamine::jump_over_tile(g->u, middle));
        CHECK(g->u.bub_pos() == origin);
    }
}

TEST_CASE("destroy_grabbed_furniture") {
    clear_all_state();
    GIVEN("Furniture grabbed by the player") {
        const tripoint_bub_ms test_origin(60, 60, 0);
        map& here = get_map();
        g->u.setpos(test_origin);
        const tripoint_bub_ms grab_point = test_origin + tripoint_rel_ms::east();
        here.furn_set(grab_point, furn_id("f_chair"));
        g->u.grab(OBJECT_FURNITURE, tripoint_rel_ms::east());
        WHEN("The furniture grabbed by the player is destroyed") {
            here.destroy(grab_point);
            THEN("The player's grab is released") {
                CHECK(g->u.get_grab_type() == OBJECT_NONE);
                CHECK(g->u.grab_point == tripoint_rel_ms::zero());
            }
        }
    }
}

TEST_CASE("spilled_liquids_become_fields_without_dropping_items", "[map][item][liquid][field]") {
    clear_all_state();

    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    for (const auto& pos : here.points_in_radius(center, 2)) {
        here.i_clear(pos);
        here.remove_field(pos, fd_blood);
        here.ter_set(pos, ter_id("t_floor"));
        here.furn_set(pos, furn_id("f_null"));
    }

    auto spilled_blood = item::spawn("blood", calendar::turn);
    spilled_blood->charges = 10;

    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(spilled_blood), false));

    auto center_items = here.i_at(center);
    CHECK(center_items.empty());

    CHECK(count_field_tiles_in_radius(here, center, 2, fd_blood) > 1);
}

TEST_CASE("repeated_liquid_spills_intensify_before_expanding", "[map][item][liquid][field]") {
    clear_all_state();

    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto water_field = field_type_id("fd_water");
    for (const auto& pos : here.points_in_radius(center, 2)) {
        here.i_clear(pos);
        here.remove_field(pos, water_field);
        here.ter_set(pos, ter_id("t_floor"));
        here.furn_set(pos, furn_id("f_null"));
    }

    auto first_pour = item::spawn("water", calendar::turn);
    first_pour->charges = 1;
    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(first_pour), false));
    CHECK(count_field_tiles_in_radius(here, center, 2, water_field) == 1);
    REQUIRE(here.get_field(center, water_field) != nullptr);
    CHECK(here.get_field(center, water_field)->get_field_intensity() == 1);

    auto second_pour = item::spawn("water", calendar::turn);
    second_pour->charges = 1;
    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(second_pour), false));
    CHECK(count_field_tiles_in_radius(here, center, 2, water_field) == 1);
    REQUIRE(here.get_field(center, water_field) != nullptr);
    CHECK(here.get_field(center, water_field)->get_field_intensity() == 2);

    auto third_pour = item::spawn("water", calendar::turn);
    third_pour->charges = 1;
    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(third_pour), false));
    CHECK(count_field_tiles_in_radius(here, center, 2, water_field) == 1);
    REQUIRE(here.get_field(center, water_field) != nullptr);
    CHECK(here.get_field(center, water_field)->get_field_intensity()
          == water_field.obj().get_max_intensity());

    auto fourth_pour = item::spawn("water", calendar::turn);
    fourth_pour->charges = 1;
    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(fourth_pour), false));

    auto center_items = here.i_at(center);
    CHECK(center_items.empty());
    CHECK(count_field_tiles_in_radius(here, center, 2, water_field) > 1);
}

TEST_CASE("field_intensity_can_make_a_tile_impassable", "[map][field][movement]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& here = get_map();
    const auto pos = tripoint_bub_ms{60, 60, 0};
    const auto foamcrete = field_type_id("fd_foamcrete");
    here.ter_set(pos, ter_id("t_floor"));
    here.furn_set(pos, furn_id("f_null"));
    here.remove_field(pos, foamcrete);

    REQUIRE(here.passable(pos));
    REQUIRE(here.add_field(pos, foamcrete, 1));
    CHECK_FALSE(here.passable(pos));

    CHECK(here.set_field_intensity(pos, foamcrete, 2) == 2);
    CHECK_FALSE(here.passable(pos));
    CHECK(here.move_cost(pos) == 0);
}

TEST_CASE(
    "liquid_drop_on_independent_map_consumes_its_source_item",
    "[map][item][liquid][field][fluid_regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    g->place_player(tripoint_bub_ms(60, 60, 0));

    auto independent = map(2);
    independent.load(get_map().get_abs_sub(), false);
    const auto center = tripoint_bub_ms(13, 13, 0);
    const auto water_field = field_type_id("fd_water");
    REQUIRE(&independent != &get_map());
    REQUIRE(independent.get_submap_at(center) != nullptr);
    for (const auto& tile : independent.points_in_radius(center, 2)) {
        independent.ter_set(tile, ter_id("t_floor"));
        independent.furn_set(tile, f_null);
        independent.i_clear(tile);
        independent.remove_field(tile, water_field);
    }

    auto direct_water = item::spawn("water_clean", calendar::turn);
    direct_water->charges = 1;
    const auto direct_result =
        independent.add_item_or_charges(center, std::move(direct_water), false);
    REQUIRE_FALSE(direct_result);
    CHECK_FALSE(direct_water);
    CHECK(independent.get_field(center, water_field) != nullptr);
    CHECK(independent.i_at(center).empty());

    independent.remove_field(center, water_field);
    independent.furn_set(center, furn_id("f_grave_stone"));
    REQUIRE(independent.has_flag("NOITEM", center));
    REQUIRE(independent.passable(center));

    auto overflow_water = item::spawn("water_clean", calendar::turn);
    overflow_water->charges = 1;
    const auto overflow_result =
        independent.add_item_or_charges(center, std::move(overflow_water), true);
    REQUIRE_FALSE(overflow_result);
    CHECK_FALSE(overflow_water);
    CHECK(independent.get_field(center, water_field) == nullptr);
    CHECK(count_field_tiles_in_radius(independent, center, 1, water_field) == 1);
    CHECK(std::ranges::all_of(independent.points_in_radius(center, 1), [&](const auto& tile) {
        return independent.i_at(tile).empty();
    }));
}

TEST_CASE(
    "gasoline_spills_scale_with_volume_instead_of_raw_charges", "[map][item][liquid][field]") {
    clear_all_state();

    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto fuel_field = field_type_id("fd_fuel");
    for (const auto& pos : here.points_in_radius(center, 12)) {
        here.i_clear(pos);
        here.remove_field(pos, fuel_field);
        here.ter_set(pos, ter_id("t_floor"));
        here.furn_set(pos, furn_id("f_null"));
    }

    auto spilled_gasoline = item::spawn("gasoline", calendar::turn);
    spilled_gasoline->charges = 10000;
    const auto max_fuel_intensity = fuel_field.obj().get_max_intensity();
    static constexpr auto spill_tile_volume = 1_liter;
    const auto spill_tiles = divide_round_up(
        units::to_milliliter(spilled_gasoline->volume()), units::to_milliliter(spill_tile_volume));
    const auto expected_visual_intensity = std::min(
        static_cast<int>(std::max<decltype(spill_tiles)>(1, spill_tiles)), 90 * max_fuel_intensity);

    REQUIRE_FALSE(here.add_item_or_charges(center, std::move(spilled_gasoline), false));
    CHECK(count_field_tiles_in_radius(here, center, 12, fuel_field) <= 90);
    CHECK(
        total_field_intensity_in_radius(here, center, 12, fuel_field) == expected_visual_intensity);
    REQUIRE(here.get_field(center, fuel_field) != nullptr);
    CHECK(here.get_field(center, fuel_field)->get_field_intensity() == max_fuel_intensity);
}
TEST_CASE("mop_spills_respects_jsonized_field_property", "[map][field][mop]") {
    clear_all_state();

    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    g->place_player(center);

    SECTION("moppable fields are removed") {
        const auto bile_field = field_type_id("fd_bile");
        here.add_field(center, bile_field);

        CHECK(here.mop_spills(center));
        CHECK(here.get_field(center, bile_field) == nullptr);
    }

    SECTION("spilled liquid fields are removed") {
        const auto water_field = field_type_id("fd_water");
        auto spilled_water = item::spawn("water_clean", calendar::turn);
        spilled_water->charges = 1;

        REQUIRE_FALSE(here.add_item_or_charges(center, std::move(spilled_water), false));
        CHECK(here.get_field(center, water_field) != nullptr);
        CHECK(here.mop_spills(center));
        CHECK(here.get_field(center, water_field) == nullptr);
    }

    SECTION("non-moppable fields remain") {
        const auto fire_field = field_type_id("fd_fire");
        here.add_field(center, fire_field);

        CHECK_FALSE(here.mop_spills(center));
        CHECK(here.get_field(center, fire_field) != nullptr);
    }

    SECTION("plain liquid fields are removed when marked moppable") {
        const auto water_field = field_type_id("fd_water");
        here.add_field(center, water_field);

        CHECK(here.mop_spills(center));
        CHECK(here.get_field(center, water_field) == nullptr);
    }
}
TEST_CASE("mapbuffer_vehicle_lookup_uses_absolute_coordinates") {
    clear_all_state();

    auto& here = get_map();
    g->place_player(tripoint_bub_ms(60, 60, 0));
    const auto local_pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(local_pos, ter_id("t_floor"));

    auto* const veh = here.add_vehicle(vproto_id("none"), local_pos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical")) >= 0);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("windshield"), true) >= 0);
    here.add_vehicle_to_cache(veh);

    const auto abs_pos = map_local_to_abs(here, local_pos);
    const auto vp = MAPBUFFER.veh_at(abs_pos);
    REQUIRE(vp.has_value());
    CHECK(&vp->vehicle() == veh);
    CHECK(MAPBUFFER.passable(abs_pos) == false);
}

TEST_CASE("place_player_can_safely_move_multiple_submaps", "[!mayfail]") {
    clear_all_state();
    // Regression test for the situation where game::place_player would misuse
    // map::shift if the resulting shift exceeded a single submap, leading to a
    // broken active item cache.
    g->place_player(tripoint_bub_ms::zero());
    CHECK(get_map().check_submap_active_item_consistency().empty());
    CHECK(get_map().get_abs_sub() == player_reality_bubble_origin().xy());
}

TEST_CASE("json_flammable_terrain_counts_as_flammable", "[map][fire]") {
    clear_all_state();

    auto& here = get_map();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(pos, ter_str_id("t_test_flammable_bool").id());

    CHECK(here.is_flammable(pos));
    CHECK_FALSE(here.has_flag("FLAMMABLE", pos));
}

TEST_CASE(
    "removing_inherited_flammable_flag_clears_terrain_flammability",
    "[map][fire][fluid_regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& here = get_map();
    const auto pos = tripoint_bub_ms{60, 60, 0};
    here.furn_set(pos, f_null);
    here.ter_set(pos, ter_str_id("t_test_flammable_hard_parent").id());
    REQUIRE(here.has_flag("FLAMMABLE_HARD", pos));
    CHECK(here.is_flammable(pos));

    here.ter_set(pos, ter_str_id("t_test_flammable_hard_removed").id());
    REQUIRE_FALSE(here.has_flag("FLAMMABLE_HARD", pos));
    CHECK_FALSE(here.is_flammable(pos));
}

TEST_CASE(
    "replacing_inherited_flammable_flag_updates_fire_classification",
    "[map][fire][fluid_regression]") {
    const auto& terrain = ter_str_id("t_test_flammable_hard_replaced_with_ash").obj();

    REQUIRE_FALSE(terrain.has_flag("FLAMMABLE_HARD"));
    REQUIRE(terrain.has_flag("FLAMMABLE_ASH"));
    CHECK(terrain.is_flammable());
    CHECK(terrain.is_ash_flammable());
    CHECK_FALSE(terrain.is_hard_flammable());
    CHECK_FALSE(terrain.is_basic_flammable());
}

TEST_CASE(
    "explicit_terrain_flammability_survives_inheritance_and_flag_changes",
    "[map][fire][fluid_regression]") {
    const auto& inherited_true = ter_str_id("t_test_flammable_true_child").obj();
    CHECK(inherited_true.is_flammable());
    CHECK(inherited_true.is_basic_flammable());

    const auto& explicit_false = ter_str_id("t_test_flammable_false_override").obj();
    REQUIRE(explicit_false.has_flag("FLAMMABLE_HARD"));
    CHECK_FALSE(explicit_false.is_flammable());
    CHECK_FALSE(explicit_false.is_hard_flammable());

    const auto& inherited_false = ter_str_id("t_test_flammable_false_child").obj();
    REQUIRE(inherited_false.has_flag("FLAMMABLE_HARD"));
    CHECK_FALSE(inherited_false.is_flammable());
    CHECK_FALSE(inherited_false.is_hard_flammable());

    const auto& inherited_false_with_changed_flags =
        ter_str_id("t_test_flammable_false_grandchild").obj();
    REQUIRE_FALSE(inherited_false_with_changed_flags.has_flag("FLAMMABLE_HARD"));
    REQUIRE(inherited_false_with_changed_flags.has_flag("FLAMMABLE_ASH"));
    CHECK_FALSE(inherited_false_with_changed_flags.is_flammable());
    CHECK_FALSE(inherited_false_with_changed_flags.is_ash_flammable());

    const auto& explicit_true = ter_str_id("t_test_flammable_true_override").obj();
    REQUIRE(explicit_true.has_flag("FLAMMABLE_ASH"));
    CHECK(explicit_true.is_flammable());
    CHECK(explicit_true.is_ash_flammable());
}

TEST_CASE(
    "gasoline_spilled_on_fire_fuels_the_same_tile",
    "[map][field][fire][liquid][fluid_regression]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& here = get_map();
    const auto pos = tripoint_bub_ms{60, 60, 0};
    const auto furniture = furn_id(GENERATE("f_null", "f_brazier"));
    const auto fuel_before_fire = GENERATE(true, false);
    const auto fuel_field = field_type_id("fd_fuel");
    CAPTURE(furniture.id().str(), fuel_before_fire);
    here.ter_set(pos, ter_id("t_rock_floor"));
    here.furn_set(pos, furniture);

    auto* sm = here.get_submap_at(pos);
    REQUIRE(sm != nullptr);
    const auto abs_sm = project_to<coords::sm>(map_local_to_abs(here, pos));
    const auto process_fields = [&]() {
        process_fields_in_submap(get_avatar().get_dimension(), *sm, abs_sm, MAPBUFFER);
    };

    if (!fuel_before_fire) {
        REQUIRE(here.add_field(pos, fd_fire, 1));
        process_fields();
    }

    auto gasoline = item::spawn("gasoline", calendar::turn);
    gasoline->charges = 1;
    REQUIRE_FALSE(here.add_item_or_charges(pos, std::move(gasoline), false));
    REQUIRE(here.get_field(pos, fuel_field) != nullptr);
    CHECK(here.i_at(pos).empty());

    if (fuel_before_fire) {
        REQUIRE(here.add_field(pos, fd_fire, 1));
        process_fields();
    }

    REQUIRE(here.get_field(pos, fd_fire) != nullptr);
    const auto fire_age_before = here.get_field(pos, fd_fire)->get_field_age();
    process_fields();

    CHECK(here.get_field(pos, fuel_field) == nullptr);
    const auto* fire_after = here.get_field(pos, fd_fire);
    REQUIRE(fire_after != nullptr);
    CHECK(fire_after->get_field_age() != fire_age_before);
}

/// Gas on a tile with a floor must spread to the tiles beside it but not fall to the z-level below.
/// Vehicle coolers and heaters rely on this spread to reach the seats (issue 11158).
/// Puts the cold or hot air that they emit on a floor tile, runs field processing for its submap
/// once, then counts the neighbours and the tile below that got the gas.
TEST_CASE("gas_on_a_floor_spreads_sideways_but_not_down", "[map][field]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    const auto gas = GENERATE(values({fd_cold_air2, fd_hot_air2}));
    CAPTURE(gas.id().str());

    auto& here = get_map();
    const auto pos = tripoint_bub_ms{65, 65, 0};
    const auto below = pos + tripoint_rel_ms::below();
    for (const auto& p : here.points_in_radius(pos, 1)) {
        here.ter_set(p, ter_id("t_floor"));
        here.furn_set(p, furn_id("f_null"));
        here.ter_set(p + tripoint_rel_ms::below(), ter_id("t_floor"));
    }
    here.build_map_cache(pos.z(), true);
    REQUIRE(here.add_field(pos, gas, 3));
    here.set_field_age(pos, gas, 1_turns);

    auto* sm = here.get_submap_at(pos);
    REQUIRE(sm != nullptr);
    const auto abs_sm = project_to<coords::sm>(map_local_to_abs(here, pos));
    process_fields_in_submap(get_avatar().get_dimension(), *sm, abs_sm, MAPBUFFER);

    const auto neighbours_with_gas =
        std::ranges::count_if(here.points_in_radius(pos, 1), [&](const auto& p) {
            return p != pos && here.get_field_intensity(p, gas) > 0;
        });
    CHECK(neighbours_with_gas > 0);
    CHECK(here.get_field_intensity(below, gas) == 0);
}

/// Warm air must stay in a room but disperse quickly under the open sky, or heaters cannot warm a
/// room. Puts the same hot air on an open tile and on a roofed tile, then runs field processing for
/// each submap once. Both tiles give one intensity to a neighbour. Only the open tile may also get
/// the outdoor aging, which shows as a high age or, if the gas decayed at once, a lost intensity.
TEST_CASE("gas_disperses_faster_only_outdoors", "[map][field]") {
    clear_all_state();
    auto& here = get_map();
    // Roofs count only inside the reality bubble, and test processes can start without its load
    // region.
    const auto had_region = here.has_active_load_region();
    const auto cleanup = on_out_of_scope([&]() {
        clear_all_state();
        if (!had_region) { here.release_active_load_region(); }
    });
    const auto bubble_begin = here.get_abs_sub();
    const auto bubble_size = point_rel_sm(here.getmapsize(), here.getmapsize());
    here.update_active_load_region(bubble_begin, bubble_begin + bubble_size);

    const auto outdoor = tripoint_bub_ms(53, 53, 0);
    const auto indoor = tripoint_bub_ms(77, 77, 0);
    for (const auto& roof : here.points_in_radius(indoor + tripoint_rel_ms::above(), 1)) {
        here.ter_set(roof, ter_id("t_flat_roof"));
    }
    here.build_map_cache(0, true);
    REQUIRE(here.is_outside(outdoor));
    REQUIRE_FALSE(here.is_outside(indoor));

    const auto process_hot_air_at = [&](const tripoint_bub_ms& pos) {
        REQUIRE(here.add_field(pos, fd_hot_air2, 3));
        here.set_field_age(pos, fd_hot_air2, 1_turns);
        auto* sm = here.get_submap_at(pos);
        REQUIRE(sm != nullptr);
        const auto& dim = get_avatar().get_dimension();
        const auto abs_sm = project_to<coords::sm>(map_local_to_abs(here, pos));
        REQUIRE(submap_loader.is_properly_requested(dim, abs_sm));
        process_fields_in_submap(dim, *sm, abs_sm, MAPBUFFER);
    };
    process_hot_air_at(outdoor);
    process_hot_air_at(indoor);

    const auto speedup = fd_hot_air2.obj().outdoor_age_speedup;
    REQUIRE(speedup > 1_minutes);
    const auto outdoor_aged_fast =
        here.get_field_intensity(outdoor, fd_hot_air2) < 2
        || here.get_field_age(outdoor, fd_hot_air2) >= speedup;
    CHECK(outdoor_aged_fast);
    CHECK(here.get_field_intensity(indoor, fd_hot_air2) == 2);
    CHECK(here.get_field_age(indoor, fd_hot_air2) < 1_minutes);
}

/// The list of light sources and the list of field emitters in a submap must not affect each other.
/// They once shared a cache, so the list that was built first replaced the other one: a heater gave
/// no heat after the lighting ran. Puts a running heater, which is too dim for the light list, and
/// a bright lamp in a submap. Builds the two lists in each order and expects one tile in each.
/// Then turns the heater off and expects it to leave the field emitter list.
TEST_CASE("light_and_field_emitter_lists_are_independent", "[map][field]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    auto& here = get_map();
    const auto heater = tripoint_bub_ms(62, 62, 0);
    const auto lamp = tripoint_bub_ms(66, 66, 0);
    here.furn_set(heater, furn_id("f_space_heater_large_on"));
    here.furn_set(lamp, furn_id("f_olight_nogrid"));

    auto heater_local = point_sm_ms{};
    auto lamp_local = point_sm_ms{};
    const auto* sm = here.get_submap_at(heater, heater_local);
    REQUIRE(sm != nullptr);
    REQUIRE(here.get_submap_at(lamp, lamp_local) == sm);

    const auto check_lights = [&]() {
        CHECK(sm->static_emitter_tiles() == std::vector{lamp_local});
    };
    const auto check_fields = [&]() {
        CHECK(sm->field_emitter_tiles() == std::vector{heater_local});
    };
    SECTION("light list first") {
        check_lights();
        check_fields();
    }
    SECTION("field emitter list first") {
        check_fields();
        check_lights();
    }

    here.furn_set(heater, furn_id("f_space_heater_large_off"));
    CHECK(sm->field_emitter_tiles().empty());
}

TEST_CASE("auto_stair_travel_finds_remembered_stairs", "[map][stair][autotravel]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    g->u.clear_map_memory();

    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto remembered_stairs = origin + tripoint_rel_ms::east() * 5;
    auto& here = get_map();

    g->u.setpos(origin);
    here.ter_set(remembered_stairs, ter_id("t_floor"));
    g->u.memorize_terrain_tile(bub_to_abs(remembered_stairs), "t_stairs_up", 0, 0);

    const auto found_stairs = g->find_local_stairs_leading_to(here, origin.z() + 1);

    REQUIRE(found_stairs);
    CHECK(*found_stairs == remembered_stairs);
}

TEST_CASE("auto_stair_travel_finds_unseen_loaded_stairs", "[map][stair][autotravel]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    g->u.clear_map_memory();

    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto unseen_stairs = origin + tripoint_rel_ms::east() * 5;
    auto& you = g->u;
    auto& here = get_map();

    you.setpos(origin);
    you.add_effect(effect_blind, 1_days, bodypart_str_id::NULL_ID());
    here.ter_set(unseen_stairs, ter_id("t_stairs_up"));

    REQUIRE(!you.sees(unseen_stairs));
    const auto found_stairs = g->find_local_stairs_leading_to(here, origin.z() + 1);

    REQUIRE(found_stairs);
    CHECK(*found_stairs == unseen_stairs);
}

TEST_CASE("auto_stair_travel_finds_ramp_transitions", "[map][stair][autotravel]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto ramp_down = origin + tripoint_rel_ms::east() * 5;
    auto& you = g->u;
    auto& here = get_map();

    you.setpos(origin);
    here.ter_set(ramp_down, ter_id("t_ramp_down_low"));

    const auto found_stairs = g->find_local_stairs_leading_to(here, origin.z() - 1);

    REQUIRE(found_stairs);
    CHECK(*found_stairs == ramp_down);
}

TEST_CASE("current_ramp_transition_finds_vertical_destination", "[map][stair][autotravel]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    const auto origin = tripoint_bub_ms(60, 60, 0);
    auto& you = g->u;
    auto& here = get_map();

    you.setpos(origin);
    here.ter_set(origin, ter_id("t_ramp_down_low"));
    here.ter_set(origin + tripoint_rel_ms::below(), ter_id("t_thconc_floor"));

    const auto found_stairs = g->find_stairs(here, origin.z() - 1, false);

    REQUIRE(found_stairs);
    CHECK(*found_stairs == origin + tripoint_rel_ms::below());
}

TEST_CASE("auto_stair_travel_route_continues_with_vertical_move", "[map][stair][autotravel]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });

    const auto origin = tripoint_bub_ms(60, 60, 0);
    const auto stairs = origin + tripoint_rel_ms::east();
    auto& you = g->u;
    auto& here = get_map();

    you.setpos(origin);
    here.ter_set(stairs, ter_id("t_stairs_up"));

    auto route = here.route(
        you.bub_pos(), stairs, you.get_legacy_pathfinding_settings(), you.get_legacy_path_avoid());
    REQUIRE(!route.empty());
    route.emplace_back(stairs.xy(), origin.z() + 1);
    you.set_destination(route);

    CHECK(you.get_next_auto_move_direction()
          == get_movement_action_from_delta(stairs - origin, iso_rotate::yes));

    you.setpos(stairs);
    CHECK(you.get_next_auto_move_direction() == ACTION_MOVE_UP);
    you.clear_destination();
}

namespace {

/// Builds a room of t_wall around `center` with walls 2 tiles away, and puts `opening` in the
/// middle of the south wall. Returns the tile 2 tiles south of the opening, outside the room.
auto build_room(const tripoint_bub_ms& center, const char* opening) -> tripoint_bub_ms {
    auto& here = get_map();
    for (const auto& wall : here.points_in_radius(center, 2)) {
        if (square_dist(wall, center) == 2) { here.ter_set(wall, ter_id("t_wall")); }
    }
    here.ter_set(center + point(0, 2), ter_id(opening));
    return center + point(0, 4);
}

/// Puts a t_floor roof over the room that build_room made around `center`, so the tiles inside are
/// not outside.
auto add_roof(const tripoint_bub_ms& center) -> void {
    auto& here = get_map();
    for (const auto& tile : here.points_in_radius(center, 2)) {
        here.ter_set(tile + tripoint_rel_ms::above(), ter_id("t_floor"));
    }
    here.build_map_cache(0);
}

} // namespace

/// Checks that a walker who can open doors finds a path into a room through a closed t_door_c.
/// Build a walled room with a closed door and route from outside to the middle of the room.
/// Expect a path that goes through the door tile.
TEST_CASE("route_goes_through_closed_doors", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto start = build_room(center, "t_door_c");

    const auto route = here.route(start, center, g->u.get_legacy_pathfinding_settings(), {});

    REQUIRE_FALSE(route.empty());
    CHECK(std::ranges::contains(route, center + point(0, 2)));
}

/// Checks that a walker does not open a door that opens only from the inside (t_door_locked has
/// OPENCLOSE_INSIDE) when it stands outside. The test map has no roof, so every tile is outside.
/// Build a walled room with that door and route from outside to the middle of the room. Expect no
/// path.
TEST_CASE("route_does_not_open_inside_only_doors_from_outside", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto start = build_room(center, "t_door_locked");

    CHECK(here.route(start, center, g->u.get_legacy_pathfinding_settings(), {}).empty());
}

/// Checks that a walker opens a door that opens only from the inside (t_door_locked) when it stands
/// inside. Build a walled room with that door and a roof, and route from the middle of the room
/// to a tile outside. Expect a path.
TEST_CASE("route_opens_inside_only_doors_from_inside", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto outside = build_room(center, "t_door_locked");
    add_roof(center);
    REQUIRE_FALSE(here.is_outside(center));

    CHECK_FALSE(here.route(center, outside, g->u.get_legacy_pathfinding_settings(), {}).empty());
}

/// Checks that a walker who cannot open doors does not path through a closed t_door_c. Build a
/// walled room with a closed door and route from outside with allow_open_doors off. Expect no
/// path.
TEST_CASE("route_does_not_open_doors_without_allow_open_doors", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto start = build_room(center, "t_door_c");
    auto settings = g->u.get_legacy_pathfinding_settings();
    settings.allow_open_doors = false;

    CHECK(here.route(start, center, settings, {}).empty());
}

/// Checks that a walker does not plan a path through an opening that stays blocked after it opens
/// it. Each opening below opens into a tile that nobody can walk through: shutters, barred windows,
/// curtains behind a grate (t_test_curtain_grate also opens from outside), and a safe. Build a
/// roofed room with the opening and route from the middle of the room to a tile outside, so even
/// openings that open only from the inside count. Expect no path for each opening.
TEST_CASE("route_does_not_enter_openings_that_stay_blocked", "[map][pathfinding]") {
    for (const auto* opening :
         {"t_reinforced_glass_shutter", "t_window_bars_curtains", "t_test_curtain_grate",
          "f_safe_c"}) {
        CAPTURE(opening);
        clear_all_state();
        auto& here = get_map();
        const auto center = tripoint_bub_ms(60, 60, 0);
        const auto is_furniture = std::string_view(opening).starts_with("f_");
        const auto outside = build_room(center, is_furniture ? "t_floor" : opening);
        if (is_furniture) { here.furn_set(center + point(0, 2), furn_id(opening)); }
        add_roof(center);

        CHECK(here.route(center, outside, g->u.get_legacy_pathfinding_settings(), {}).empty());
    }
    clear_all_state();
}

/// Checks that a walker opens a door made of furniture (f_canvas_door on a floor). Build a walled
/// room with that door and route from outside to the middle of the room. Expect a path that goes
/// through the door tile.
TEST_CASE("route_goes_through_closed_furniture_doors", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto start = build_room(center, "t_floor");
    here.furn_set(center + point(0, 2), furn_id("f_canvas_door"));

    const auto route = here.route(start, center, g->u.get_legacy_pathfinding_settings(), {});

    REQUIRE_FALSE(route.empty());
    CHECK(std::ranges::contains(route, center + point(0, 2)));
}

/// Checks that a walker who can climb (climb_cost 3, as NPCs have) still does not open a door
/// that opens only from the inside (t_door_locked) when it stands outside. Build a walled room with
/// that door and route from outside with climb_cost 3 and no bashing. Expect no path.
TEST_CASE(
    "route_does_not_open_inside_only_doors_from_outside_when_climbing", "[map][pathfinding]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto center = tripoint_bub_ms(60, 60, 0);
    const auto start = build_room(center, "t_door_locked");
    auto settings = g->u.get_legacy_pathfinding_settings();
    settings.climb_cost = 3;
    settings.bash_strength = 0;

    CHECK(here.route(start, center, settings, {}).empty());
}

TEST_CASE("mapbuffer_resident_lookup_uses_absolute_coordinates") {
    clear_all_state();

    auto& buffer = MAPBUFFER;
    const auto sm_pos = tripoint_abs_sm(1200, -1200, 0);
    const auto resident_only = mapbuffer_lookup_options{
        .mode = mapbuffer_lookup_mode::resident_only};
    const auto cleanup = on_out_of_scope([&]() {
        buffer.unload_omt(project_to<coords::omt>(sm_pos), false);
    });

    auto* const sm = add_absolute_test_submap(buffer, sm_pos, ter_id("t_rock"));
    REQUIRE(sm != nullptr);

    CHECK(buffer.get_submap(sm_pos, resident_only) == sm);

    const auto tile_pos = project_to<coords::ms>(sm_pos) + tripoint_rel_ms(3, 4, 0);
    const auto local_tile_pos = point_sm_ms(3, 4);
    const auto terrain = buffer.get_ter(tile_pos, resident_only);
    REQUIRE(terrain.has_value());
    CHECK(*terrain == ter_id("t_rock"));
    CHECK(buffer.set_ter(tile_pos, ter_id("t_dirt"), resident_only));
    CHECK(buffer.get_ter(tile_pos, resident_only) == ter_id("t_dirt"));
    REQUIRE(buffer.ter_vars(tile_pos, resident_only) != nullptr);
    buffer.ter_vars(tile_pos, resident_only)->set("test_var", "terrain");
    CHECK(sm->get_ter_vars(local_tile_pos).get("test_var") == "terrain");

    const auto furniture = furn_str_id("f_console_table").id();
    CHECK(buffer.get_furn(tile_pos, resident_only) == f_null);
    CHECK(buffer.set_furn(tile_pos, furniture, resident_only));
    CHECK(buffer.get_furn(tile_pos, resident_only) == furniture);
    REQUIRE(buffer.furn_vars(tile_pos, resident_only) != nullptr);
    buffer.furn_vars(tile_pos, resident_only)->set("test_var", "furniture");
    CHECK(sm->get_furn_vars(local_tile_pos).get("test_var") == "furniture");

    const auto trap = trap_str_id("tr_bubblewrap").id();
    CHECK(buffer.get_trap(tile_pos, resident_only) == tr_null);
    CHECK(buffer.set_trap(tile_pos, trap, resident_only));
    CHECK(buffer.get_trap(tile_pos, resident_only) == trap);

    CHECK(buffer.get_radiation(tile_pos, resident_only) == 0);
    CHECK(buffer.set_radiation(tile_pos, 7, resident_only));
    CHECK(buffer.get_radiation(tile_pos, resident_only) == 7);
    CHECK(buffer.adjust_radiation(tile_pos, 5, resident_only) == 12);
    CHECK(buffer.get_radiation(tile_pos, resident_only) == 12);

    CHECK(buffer.get_lum(tile_pos, resident_only) == 0);
    CHECK(buffer.set_lum(tile_pos, 3, resident_only));
    CHECK(buffer.get_lum(tile_pos, resident_only) == 3);
    CHECK(buffer.get_temperature(tile_pos, resident_only) == 0);
    CHECK(buffer.set_temperature(tile_pos, 42, resident_only));
    CHECK(buffer.get_temperature(tile_pos, resident_only) == 42);
    CHECK(buffer.get_field(tile_pos, resident_only) == &sm->get_field(local_tile_pos));
    CHECK_FALSE(buffer.has_field_at(tile_pos, resident_only));
    CHECK(buffer.get_field_entry(tile_pos, fd_fire, resident_only) == nullptr);
    CHECK(buffer.get_field_age(tile_pos, fd_fire, resident_only) == -1_turns);
    CHECK(buffer.get_field_intensity(tile_pos, fd_fire, resident_only) == 0);
    CHECK(buffer.add_field(
        tile_pos,
        {
            .type = fd_fire,
            .intensity = 1,
            .age = 5_turns,
            .lookup = resident_only,
        }));
    REQUIRE(buffer.get_field_entry(tile_pos, fd_fire, resident_only) != nullptr);
    CHECK(buffer.has_field_at(tile_pos, resident_only));
    CHECK(sm->field_count == 1);
    REQUIRE_FALSE(sm->field_cache.empty());
    CHECK(sm->field_cache.back() == local_tile_pos);
    CHECK(buffer.get_field_age(tile_pos, fd_fire, resident_only) == 5_turns);
    CHECK(buffer.get_field_intensity(tile_pos, fd_fire, resident_only) == 1);
    CHECK(
        buffer.set_field_age(
            tile_pos,
            {
                .type = fd_fire,
                .age = 10_turns,
                .lookup = resident_only,
            })
        == 10_turns);
    CHECK(
        buffer.mod_field_age(
            tile_pos,
            {
                .type = fd_fire,
                .age = 2_turns,
                .lookup = resident_only,
            })
        == 12_turns);
    CHECK(
        buffer.set_field_intensity(
            tile_pos,
            {
                .type = fd_fire,
                .intensity = 3,
                .lookup = resident_only,
            })
        == 3);
    const auto max_fire_intensity = fd_fire.obj().get_max_intensity();
    CHECK(
        buffer.mod_field_intensity(
            tile_pos,
            {
                .type = fd_fire,
                .intensity = 2,
                .lookup = resident_only,
            })
        == max_fire_intensity);
    CHECK(buffer.get_field_intensity(tile_pos, fd_fire, resident_only) == max_fire_intensity);
    CHECK(buffer.remove_field(tile_pos, fd_fire, resident_only));
    CHECK_FALSE(buffer.remove_field(tile_pos, fd_fire, resident_only));
    CHECK_FALSE(buffer.has_field_at(tile_pos, resident_only));
    CHECK(sm->field_count == 0);
    CHECK(buffer.get_items(tile_pos, resident_only) == &sm->get_items(local_tile_pos));
    CHECK(sm->get_items(local_tile_pos).empty());
    CHECK(buffer.set_furn(tile_pos, f_null, resident_only));
    auto aspirin_stack =
        item::spawn("aspirin", calendar::start_of_cataclysm, item::default_charges_tag());
    auto aspirin_charges = aspirin_stack->charges;
    CHECK_FALSE(buffer.add_item_or_charges(
        tile_pos, std::move(aspirin_stack),
        {
            .overflow = false,
            .lookup = resident_only,
        }));
    REQUIRE(sm->get_items(local_tile_pos).size() == 1);
    CHECK(sm->get_items(local_tile_pos).front()->charges == aspirin_charges);
    auto more_aspirin =
        item::spawn("aspirin", calendar::start_of_cataclysm, item::default_charges_tag());
    aspirin_charges += more_aspirin->charges;
    CHECK_FALSE(buffer.add_item_or_charges(
        tile_pos, std::move(more_aspirin),
        {
            .overflow = false,
            .lookup = resident_only,
        }));
    REQUIRE(sm->get_items(local_tile_pos).size() == 1);
    CHECK(sm->get_items(local_tile_pos).front()->charges == aspirin_charges);
    auto blocked_item = item::spawn("rock", calendar::start_of_cataclysm);
    CHECK(buffer.set_furn(tile_pos, furn_str_id("f_no_item").id(), resident_only));
    auto returned_blocked_item = buffer.add_item_or_charges(
        tile_pos, std::move(blocked_item),
        {
            .overflow = false,
            .lookup = resident_only,
        });
    CHECK(returned_blocked_item != nullptr);
    CHECK(sm->get_items(local_tile_pos).size() == 1);
    CHECK(buffer.set_furn(tile_pos, furniture, resident_only));
    auto removed_aspirin = buffer.clear_items(tile_pos, resident_only);
    CHECK(removed_aspirin.size() == 1);

    auto active_item =
        item::spawn("firecracker_act", calendar::start_of_cataclysm, item::default_charges_tag());
    active_item->activate();
    REQUIRE(active_item->needs_processing());
    auto* const active_item_ptr = &*active_item;
    CHECK_FALSE(buffer.add_item(tile_pos, std::move(active_item), resident_only));
    CHECK(sm->get_items(local_tile_pos).size() == 1);
    CHECK_FALSE(sm->active_items.empty());
    auto removed_active_item = buffer.remove_item(tile_pos, active_item_ptr, resident_only);
    CHECK(removed_active_item != nullptr);
    CHECK(sm->get_items(local_tile_pos).empty());
    CHECK(sm->active_items.empty());

    CHECK(buffer.get_lum(tile_pos, resident_only) == 0);
    auto light_item =
        item::spawn("glowstick_lit", calendar::start_of_cataclysm, item::default_charges_tag());
    REQUIRE(light_item->is_emissive());
    CHECK_FALSE(buffer.add_item(tile_pos, std::move(light_item), resident_only));
    CHECK(buffer.get_lum(tile_pos, resident_only) == 1);
    auto cleared_items = buffer.clear_items(tile_pos, resident_only);
    CHECK(cleared_items.size() == 1);
    CHECK(buffer.get_lum(tile_pos, resident_only) == 0);
    CHECK(sm->active_items.empty());
    CHECK_FALSE(buffer.has_graffiti_at(tile_pos, resident_only));
    CHECK(buffer.graffiti_at(tile_pos, resident_only) == "");
    CHECK(buffer.set_graffiti(tile_pos, "absolute graffiti", resident_only));
    CHECK(buffer.has_graffiti_at(tile_pos, resident_only));
    CHECK(buffer.graffiti_at(tile_pos, resident_only) == "absolute graffiti");
    CHECK(buffer.delete_graffiti(tile_pos, resident_only));
    CHECK_FALSE(buffer.has_graffiti_at(tile_pos, resident_only));
    CHECK(buffer.set_signage(tile_pos, "absolute signage", resident_only));
    CHECK(buffer.get_signage(tile_pos, resident_only) == "");
    CHECK(buffer.delete_signage(tile_pos, resident_only));
    CHECK_FALSE(buffer.has_computer(tile_pos, resident_only));
    CHECK(buffer.set_computer(tile_pos, computer("absolute terminal", 1), resident_only));
    CHECK(buffer.has_computer(tile_pos, resident_only));
    CHECK(buffer.get_computer(tile_pos, resident_only) != nullptr);
    CHECK(buffer.delete_computer(tile_pos, resident_only));
    CHECK_FALSE(buffer.has_computer(tile_pos, resident_only));
    CHECK(
        buffer.add_computer(
            tile_pos,
            {
                .name = "absolute generated terminal",
                .security = 2,
                .lookup = resident_only,
            })
        != nullptr);
    CHECK(buffer.get_ter(tile_pos, resident_only) == t_console);
    CHECK(buffer.has_computer(tile_pos, resident_only));
    CHECK(buffer.partial_con_at(tile_pos, resident_only) == nullptr);
    CHECK(buffer.partial_con_set(
        tile_pos, std::make_unique<partial_con>(tile_pos, buffer.get_dimension_id()),
        resident_only));
    CHECK(buffer.partial_con_at(tile_pos, resident_only) != nullptr);
    CHECK(buffer.partial_con_remove(tile_pos, resident_only));
    CHECK(buffer.partial_con_at(tile_pos, resident_only) == nullptr);

    const auto missing_sm = sm_pos + tripoint_rel_sm(10, 0, 0);
    const auto missing_tile = project_to<coords::ms>(missing_sm);
    CHECK(buffer.get_submap(missing_sm, resident_only) == nullptr);
    CHECK_FALSE(buffer.get_ter(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_ter(missing_tile, ter_id("t_dirt"), resident_only));
    CHECK(buffer.ter_vars(missing_tile, resident_only) == nullptr);
    CHECK_FALSE(buffer.get_furn(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_furn(missing_tile, furniture, resident_only));
    CHECK(buffer.furn_vars(missing_tile, resident_only) == nullptr);
    CHECK_FALSE(buffer.get_trap(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_trap(missing_tile, trap, resident_only));
    CHECK_FALSE(buffer.get_radiation(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_radiation(missing_tile, 7, resident_only));
    CHECK_FALSE(buffer.adjust_radiation(missing_tile, 5, resident_only).has_value());
    CHECK_FALSE(buffer.get_lum(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_lum(missing_tile, 3, resident_only));
    CHECK_FALSE(buffer.get_temperature(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_temperature(missing_tile, 42, resident_only));
    CHECK(buffer.get_field(missing_tile, resident_only) == nullptr);
    CHECK_FALSE(buffer.has_field_at(missing_tile, resident_only));
    CHECK(buffer.get_field_entry(missing_tile, fd_fire, resident_only) == nullptr);
    CHECK_FALSE(buffer.get_field_age(missing_tile, fd_fire, resident_only).has_value());
    CHECK_FALSE(buffer.get_field_intensity(missing_tile, fd_fire, resident_only).has_value());
    CHECK_FALSE(
        buffer
            .set_field_age(
                missing_tile,
                {
                    .type = fd_fire,
                    .age = 10_turns,
                    .lookup = resident_only,
                })
            .has_value());
    CHECK_FALSE(
        buffer
            .set_field_intensity(
                missing_tile,
                {
                    .type = fd_fire,
                    .intensity = 3,
                    .lookup = resident_only,
                })
            .has_value());
    CHECK_FALSE(buffer.add_field(
        missing_tile,
        {
            .type = fd_fire,
            .intensity = 1,
            .lookup = resident_only,
        }));
    CHECK_FALSE(buffer.remove_field(missing_tile, fd_fire, resident_only));
    CHECK(buffer.get_items(missing_tile, resident_only) == nullptr);
    auto missing_item = item::spawn("rock");
    auto unplaced_item = buffer.add_item(missing_tile, std::move(missing_item), resident_only);
    CHECK(unplaced_item != nullptr);
    CHECK(buffer.remove_item(missing_tile, &*unplaced_item, resident_only) == nullptr);
    CHECK(buffer.clear_items(missing_tile, resident_only).empty());
    CHECK_FALSE(buffer.has_graffiti_at(missing_tile, resident_only));
    CHECK_FALSE(buffer.graffiti_at(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_graffiti(missing_tile, "missing", resident_only));
    CHECK_FALSE(buffer.delete_graffiti(missing_tile, resident_only));
    CHECK_FALSE(buffer.has_signage(missing_tile, resident_only));
    CHECK_FALSE(buffer.get_signage(missing_tile, resident_only).has_value());
    CHECK_FALSE(buffer.set_signage(missing_tile, "missing", resident_only));
    CHECK_FALSE(buffer.delete_signage(missing_tile, resident_only));
    CHECK_FALSE(buffer.has_computer(missing_tile, resident_only));
    CHECK(buffer.get_computer(missing_tile, resident_only) == nullptr);
    CHECK_FALSE(buffer.set_computer(missing_tile, computer("missing", 1), resident_only));
    CHECK(
        buffer.add_computer(
            missing_tile,
            {
                .name = "missing",
                .security = 1,
                .lookup = resident_only,
            })
        == nullptr);
    CHECK_FALSE(buffer.delete_computer(missing_tile, resident_only));
    CHECK(buffer.partial_con_at(missing_tile, resident_only) == nullptr);
    CHECK_FALSE(buffer.partial_con_set(
        missing_tile, std::make_unique<partial_con>(missing_tile, buffer.get_dimension_id()),
        resident_only));
    CHECK_FALSE(buffer.partial_con_remove(missing_tile, resident_only));
}

TEST_CASE("mapbuffer_simulated_lookup_uses_load_manager_membership") {
    clear_all_state();

    static const dimension_id dim_id("mapbuffer_lookup_test_dim");
    auto& buffer = MAPBUFFER_REGISTRY.get(dim_id);
    const auto sm_pos = tripoint_abs_sm(1300, -1300, 0);
    auto full_handle = load_request_handle{};
    const auto cleanup = on_out_of_scope([&]() {
        submap_loader.release_load(full_handle);
        MAPBUFFER_REGISTRY.unload_dimension(dim_id);
    });
    auto* const sm = add_absolute_test_submap(buffer, sm_pos, ter_id("t_rock"));
    REQUIRE(sm != nullptr);
    const auto request_begin = sm_pos.xy();
    const auto request_end = request_begin + point_rel_sm(1, 1);

    const auto lazy_handle = submap_loader.request_load(
        load_request_source::lazy_border, dim_id, request_begin, request_end);
    CHECK(buffer.get_submap(sm_pos) == nullptr);
    submap_loader.release_load(lazy_handle);

    full_handle =
        submap_loader.request_load(load_request_source::script, dim_id, request_begin, request_end);
    CHECK(buffer.get_submap(sm_pos) == sm);
}

TEST_CASE("mapbuffer_load_or_generate_lookup_is_explicit") {
    clear_all_state();

    auto& buffer = MAPBUFFER;
    const auto sm_pos = tripoint_abs_sm(1400, -1400, 0);
    const auto cleanup = on_out_of_scope([&]() {
        buffer.unload_omt(project_to<coords::omt>(sm_pos), false);
    });
    const auto load_from_disk = mapbuffer_lookup_options{
        .mode = mapbuffer_lookup_mode::load_from_disk};
    const auto load_or_generate = mapbuffer_lookup_options{
        .mode = mapbuffer_lookup_mode::load_or_generate};
    const auto resident_only = mapbuffer_lookup_options{
        .mode = mapbuffer_lookup_mode::resident_only};

    REQUIRE(buffer.lookup_submap_in_memory(sm_pos) == nullptr);
    CHECK(buffer.get_submap(sm_pos, load_from_disk) == nullptr);
    CHECK(buffer.lookup_submap_in_memory(sm_pos) == nullptr);

    submap* const generated = buffer.get_submap(sm_pos, load_or_generate);
    REQUIRE(generated != nullptr);
    CHECK(buffer.lookup_submap_in_memory(sm_pos) == generated);
    CHECK(buffer.get_ter(project_to<coords::ms>(sm_pos), resident_only).has_value());
}

TEST_CASE("creature_mapbuffer_cache_tracks_dimension_registry_slots") {
    clear_all_state();

    static const dimension_id dim_id("creature_mapbuffer_cache_test_dim");
    const auto cleanup = on_out_of_scope([&]() { MAPBUFFER_REGISTRY.unload_dimension(dim_id); });
    MAPBUFFER_REGISTRY.unload_dimension(dim_id);

    auto critter = monster(mtype_id("mon_zombie"));
    critter.set_dimension(dim_id);

    CHECK(critter.find_mapbuffer() == nullptr);

    mapbuffer& created = critter.get_mapbuffer();
    CHECK(&created == MAPBUFFER_REGISTRY.find(dim_id));
    CHECK(critter.find_mapbuffer() == &created);

    MAPBUFFER_REGISTRY.unload_dimension(dim_id);
    CHECK(critter.find_mapbuffer() == nullptr);

    mapbuffer& recreated = critter.get_mapbuffer();
    CHECK(&recreated == MAPBUFFER_REGISTRY.find(dim_id));
}

TEST_CASE("free_bubble_conversions_follow_avatar_position") {
    clear_states(state::avatar | state::creature);

    auto& you = get_avatar();
    const auto player_sm = tripoint_abs_sm(100, 200, 2);
    const auto player_offset = tripoint_rel_ms(3, 4, 0);
    const auto player_abs = project_to<coords::ms>(player_sm) + player_offset;
    you.Character::setpos(player_abs);

    const auto expected_origin = player_sm - tripoint_rel_sm(g_half_mapsize, g_half_mapsize, 0);
    const auto expected_bub = tripoint_bub_ms(
        g_half_mapsize_x + player_offset.x(), g_half_mapsize_y + player_offset.y(), player_abs.z());

    CHECK(player_reality_bubble_origin() == expected_origin);
    CHECK(abs_to_bub(player_abs) == expected_bub);
    CHECK(bub_to_abs(expected_bub) == player_abs);
    CHECK(abs_to_bub(player_sm) == tripoint_bub_sm(g_half_mapsize, g_half_mapsize, player_abs.z()));
    CHECK(bub_to_abs(tripoint_bub_sm(g_half_mapsize, g_half_mapsize, player_abs.z())) == player_sm);
    CHECK(abs_to_bub(player_sm.xy()) == point_bub_sm(g_half_mapsize, g_half_mapsize));
    CHECK(bub_to_abs(point_bub_sm(g_half_mapsize, g_half_mapsize)) == player_sm.xy());
    CHECK(you.bub_pos() == expected_bub);
    CHECK(g->critter_at<avatar>(player_abs) == &you);

    const auto moved_bub =
        tripoint_bub_ms(g_half_mapsize_x + 1, g_half_mapsize_y + 2, player_abs.z());
    const auto moved_abs = bub_to_abs(moved_bub);
    you.Character::setpos(moved_abs);
    CHECK(you.abs_pos() == moved_abs);
    CHECK(you.bub_pos() == moved_bub);
}

TEST_CASE("reality_bubble_origin_helpers_use_explicit_size") {
    const auto player_sm = tripoint_abs_sm(100, 200, 2);
    const auto player_abs = project_to<coords::ms>(player_sm) + tripoint_rel_ms(3, 4, 0);

    const auto size_four_origin = reality_bubble_origin_from_player(player_abs, 4);
    CHECK(size_four_origin == player_sm - tripoint_rel_sm(5, 5, 0));
    CHECK(reality_bubble_center_from_origin(size_four_origin, 4) == player_sm);

    const auto size_zero_origin = reality_bubble_origin_from_player(player_abs, 0);
    CHECK(size_zero_origin == player_sm - tripoint_rel_sm(1, 1, 0));
    CHECK(reality_bubble_center_from_origin(size_zero_origin, 0) == player_sm);
}

TEST_CASE("avatar_setpos_updates_map_from_absolute_position") {
    clear_all_state();

    auto& here = get_map();
    auto& you = get_avatar();
    const auto old_origin = here.get_abs_sub();
    const auto destination = tripoint_bub_ms(g_half_mapsize_x + SEEX, g_half_mapsize_y, 0);
    const auto destination_abs = map_local_to_abs(here, destination);

    you.setpos(destination_abs);

    CHECK(here.get_abs_sub() == old_origin + point_rel_sm(1, 0));
    CHECK(here.get_abs_sub() == player_reality_bubble_origin().xy());
    CHECK(you.abs_pos() == destination_abs);
    CHECK(you.bub_pos() == tripoint_bub_ms(g_half_mapsize_x, g_half_mapsize_y, 0));
    CHECK(g->update_map(you) == point_rel_sm::zero());
}

/// Cross one edge of the central submap and step back. The first tile beyond the edge
/// keeps the loaded grid in place. A second step must shift it, even in the same submap.
TEST_CASE("walking_across_a_submap_edge_holds_one_tile", "[map][walking]") {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto had_region = here.has_active_load_region();
    const auto old_pos = you.abs_pos();
    const auto old_origin = here.get_abs_sub();
    const auto restore_border = restore_on_out_of_scope(lazy_border_enabled);
    lazy_border_enabled = false;
    const auto restore = on_out_of_scope([&] {
        you.setpos(old_pos);
        if (!had_region) {
            here.release_active_load_region();
            submap_loader.drain_lazy_loads();
            submap_loader.flush_prev_desired();
        }
    });
    const auto size = here.getmapsize();
    here.update_active_load_region(old_origin, old_origin + point_rel_sm(size, size));
    REQUIRE(here.has_active_load_region());
    const auto dir = GENERATE(point_east, point_west, point_north, point_south);
    const auto edge = tripoint_bub_ms(
        g_half_mapsize_x + (dir.x > 0 ? SEEX - 1 : 0),
        g_half_mapsize_y + (dir.y > 0 ? SEEY - 1 : 0), 0);
    you.setpos(edge);
    const auto origin = here.get_abs_sub();
    const auto start = you.abs_pos();
    const auto step = tripoint_rel_ms(dir.x, dir.y, 0);
    you.setpos(start + step);
    CHECK(here.get_abs_sub() == origin);
    CHECK(you.bub_pos() == edge + step);
    CHECK(bub_to_abs(you.bub_pos()) == you.abs_pos());
    CHECK(abs_to_bub(you.abs_pos()) == you.bub_pos());
    you.setpos(start);
    CHECK(here.get_abs_sub() == origin);
    you.setpos(start + step);
    you.setpos(start + step + step);
    CHECK(here.get_abs_sub() == origin + point_rel_sm(dir));
    CHECK(here.get_abs_sub() == player_reality_bubble_origin().xy());
    CHECK(map_local_to_abs(here, you.bub_pos()) == you.abs_pos());
}

/// Shrink the bubble one step east of center. Both navigation targets must still
/// point to the same world tiles after the unequal horizontal and vertical shifts.
TEST_CASE("resizing_at_a_deferred_submap_edge", "[map][walking]") {
    clear_all_state();
    auto& you = get_avatar();
    const auto old_size = g_reality_bubble_size;
    const auto old_pos = you.abs_pos();
    const auto cleanup = on_out_of_scope([&] {
        clear_creatures();
        you.setpos(old_pos);
        g->resize_reality_bubble_to(old_size);
        clear_all_state();
    });
    g->resize_reality_bubble_to(6);
    const auto edge = tripoint_bub_ms(g_half_mapsize_x + SEEX - 1, g_half_mapsize_y, 0);
    you.setpos(edge);
    const auto origin = get_map().get_abs_sub();
    you.setpos(edge + tripoint_rel_ms::east());
    REQUIRE(get_map().get_abs_sub() == origin);
    auto& mon = spawn_test_monster("mon_dog", edge);
    mon.set_dest(edge + tripoint_rel_ms::north());
    mon.wander_to(edge + tripoint_rel_ms::south(), 10);
    const auto target = bub_to_abs(mon.move_target());
    const auto wander = bub_to_abs(mon.wander_pos);

    g->resize_reality_bubble_to(4);
    CHECK(get_map().get_abs_sub() == origin + point_rel_sm(3, 2));
    CHECK(bub_to_abs(mon.move_target()) == target);
    CHECK(bub_to_abs(mon.wander_pos) == wander);
}

TEST_CASE("monster_tracker_uses_absolute_positions") {
    clear_all_state();

    auto& here = get_map();
    auto& you = get_avatar();
    const auto player_center = tripoint_bub_ms(g_half_mapsize_x, g_half_mapsize_y, 0);
    you.setpos(map_local_to_abs(here, player_center));

    const auto monster_start = player_center + point_rel_ms(2, 0);
    auto* const mon = g->place_critter_at(mtype_id("mon_zombie"), monster_start);
    REQUIRE(mon != nullptr);
    const auto monster_abs = mon->abs_pos();

    CHECK(mon->bub_pos() == monster_start);
    CHECK(g->critter_at<monster>(monster_start) == mon);
    CHECK(g->critter_at<monster>(monster_abs) == mon);

    you.setpos(you.abs_pos() + tripoint_rel_ms(SEEX, 0, 0));
    const auto player_shifted_monster_pos = abs_to_bub(monster_abs);
    CHECK(mon->abs_pos() == monster_abs);
    CHECK(mon->bub_pos() == player_shifted_monster_pos);
    CHECK(g->critter_at<monster>(monster_abs) == mon);
    CHECK(g->critter_at<monster>(player_shifted_monster_pos) == mon);
    CHECK(g->critter_at<monster>(monster_start) == nullptr);

    const auto moved_abs = monster_abs + tripoint_rel_ms(1, 0, 0);
    mon->setpos(moved_abs);
    const auto moved_bub = abs_to_bub(moved_abs);
    CHECK(mon->abs_pos() == moved_abs);
    CHECK(g->critter_at<monster>(moved_bub) == mon);
    CHECK(g->critter_at<monster>(player_shifted_monster_pos) == nullptr);
}

TEST_CASE("binding_dimensions_rebuilds_vehicle_caches", "[map][vehicle][dimension]") {
    clear_all_state();
    auto& here = get_map();
    const auto original_dim = here.get_bound_dimension();
    const auto other_dim = dimension_id("vehicle_cache_rebinding");
    const auto cleanup = on_out_of_scope([&]() {
        here.bind_dimension(original_dim);
        MAPBUFFER_REGISTRY.unload_dimension(other_dim);
        clear_vehicles();
    });
    const auto pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(pos, ter_id("t_floor"));
    auto* const veh = here.add_vehicle(vproto_id("none"), pos, 0_degrees, 0, 0);
    REQUIRE(veh != nullptr);
    REQUIRE(veh->install_part(tripoint_mnt_veh::zero(), vpart_id("frame_vertical")) >= 0);
    here.add_vehicle_to_cache(veh);
    REQUIRE(here.get_cache_ref(0).vehicle_list.contains(veh));
    REQUIRE_FALSE(here.get_vehicles().empty());

    here.bind_dimension(other_dim);
    CHECK(here.get_cache_ref(0).vehicle_list.empty());
    CHECK(here.get_cache_ref(0).veh_cached_parts.empty());
    CHECK(here.get_vehicles().empty());

    here.bind_dimension(original_dim);
    CHECK(here.get_cache_ref(0).vehicle_list.contains(veh));
    CHECK_FALSE(here.get_vehicles().empty());
    here.bind_dimension(original_dim);
    CHECK(here.get_cache_ref(0).vehicle_list.contains(veh));
}

TEST_CASE("placed_monsters_inherit_bound_dimension") {
    clear_all_state();

    auto& here = get_map();
    const auto original_dim = here.get_bound_dimension();
    const auto test_dim = dimension_id("placed_monsters_inherit_bound_dimension");
    const auto cleanup = on_out_of_scope([&]() {
        g->clear_zombies();
        here.bind_dimension(original_dim);
        MAPBUFFER_REGISTRY.unload_dimension(test_dim);
    });

    here.bind_dimension(test_dim);

    const auto monster_pos = tripoint_bub_ms(g_half_mapsize_x + 2, g_half_mapsize_y, 0);
    auto* const mon = g->place_critter_at(mtype_id("mon_zombie"), monster_pos);

    REQUIRE(mon != nullptr);
    CHECK(mon->get_dimension() == test_dim);
}

static auto operator<<(std::ostream& os, const ter_id& tid) -> std::ostream& {
    os << tid.id().c_str();
    return os;
}

TEST_CASE("tree_terrain_supports_climbing_destination_above") {
    clear_all_state();
    auto& here = get_map();

    static const ter_str_id t_tree("t_tree");
    static const ter_str_id t_open_air("t_open_air");
    const auto tree_pos = tripoint_bub_ms(65, 65, 0);
    const auto climb_destination = tree_pos + tripoint_above;

    here.ter_set(tree_pos, t_tree);
    here.ter_set(climb_destination, t_open_air);

    CHECK(here.supports_above(tree_pos));
    CHECK(here.has_floor_or_support(climb_destination));
}

/* Uncomment when omt pillar stair linkage from #9566 is enabled
TEST_CASE( "omt_pillar_post_pass_links_generated_stairs" )
{
    clear_all_state();
    auto &here = get_map();

    static const ter_str_id t_floor( "t_floor" );
    static const ter_str_id t_open_air( "t_open_air" );
    static const ter_str_id t_stairs_down( "t_stairs_down" );
    static const ter_str_id t_stairs_up( "t_stairs_up" );

    const auto stairs_up_pos = tripoint_bub_ms( 65, 65, 0 );
    const auto missing_down_pos = stairs_up_pos + tripoint_above;
    here.ter_set( stairs_up_pos, t_stairs_up );
    here.ter_set( missing_down_pos, t_open_air );

    auto &buffer = here.get_mapbuffer();
    buffer.run_omt_pillar_post_pass(
        project_to<coords::omt>( map_local_to_abs( here, stairs_up_pos ) ).xy() );

    CHECK( here.ter( missing_down_pos ) == t_stairs_down );

    const auto stairs_down_pos = tripoint_bub_ms( 66, 65, 1 );
    const auto missing_up_pos = stairs_down_pos + tripoint_below;
    here.ter_set( stairs_down_pos, t_stairs_down );
    here.ter_set( missing_up_pos, t_floor );

    buffer.run_omt_pillar_post_pass(
        project_to<coords::omt>( map_local_to_abs( here, stairs_down_pos ) ).xy() );

    CHECK( here.ter( missing_up_pos ) == t_stairs_up );
}
*/

TEST_CASE("bash_through_roof_can_destroy_multiple_times") {
    clear_all_state();
    map& here = get_map();

    static const ter_str_id t_fragile_roof("t_fragile_roof");
    static const ter_str_id t_strong_roof("t_strong_roof");
    static const ter_str_id t_rock_floor_no_roof("t_rock_floor_no_roof");
    static const ter_str_id t_open_air("t_open_air");
    static const tripoint_bub_ms p(65, 65, 1);
    WHEN("A wall has a matching roof above it, but the roof turns to a stronger roof on successful "
         "bash") {
        static const ter_str_id t_fragile_wall("t_fragile_wall");
        here.ter_set(p + tripoint_below, t_fragile_wall);
        here.ter_set(p, t_fragile_roof);
        AND_WHEN("The roof is bashed with only enough strength to destroy the weaker roof type") {
            here.bash(p, 10, false, false, true);
            THEN("The roof turns to the stronger type and the wall doesn't change") {
                CHECK(here.ter(p) == t_strong_roof);
                CHECK(here.ter(p + tripoint_below) == t_fragile_wall);
            }
        }

        AND_WHEN("The roof is bashed with enough strength to destroy any roof") {
            here.bash(p, 1000, false, false, true);
            THEN("Both the roof and the wall are destroyed") {
                CHECK(here.ter(p) == t_open_air);
                CHECK(here.ter(p + tripoint_below) == t_rock_floor_no_roof);
            }
        }
    }

    WHEN("A passable floor has a matching roof above it, but both the roof and the floor turn into "
         "stronger variants on destroy") {
        static const ter_str_id t_fragile_floor("t_fragile_floor");
        here.ter_set(p + tripoint_below, t_fragile_floor);
        here.ter_set(p, t_fragile_roof);
        AND_WHEN("The roof is bashed with only enough strength to destroy the weaker roof type") {
            here.bash(p, 10, false, false, true);
            THEN("The roof turns to the stronger type and the floor doesn't change") {
                CHECK(here.ter(p) == t_strong_roof);
                CHECK(here.ter(p + tripoint_below) == t_fragile_floor);
            }
        }

        AND_WHEN("The roof is bashed with enough strength to destroy any roof") {
            here.bash(p, 1000, false, false, true);
            THEN("Both the roof and the floor are completely destroyed to default terrain") {
                CHECK(here.ter(p) == t_open_air);
                CHECK(here.ter(p + tripoint_below) == t_rock_floor_no_roof);
            }
        }
    }
}

TEST_CASE("flammable_fields_can_be_ignited", "[map][field][fire]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([]() { clear_all_state(); });
    auto& here = get_map();
    const auto pos = tripoint_bub_ms(60, 60, 0);
    here.ter_set(pos, ter_str_id("t_rock_floor").id());
    here.furn_set(pos, f_null);
    const auto fuel = field_type_id(
        GENERATE("fd_fuel", "fd_sticky_fuel", "fd_oil", "fd_alcohol_strong", "test_fd_flammable"));
    const auto inert = field_type_id(GENERATE("test_fd_nonflammable", "fd_alcohol"));
    REQUIRE(here.add_field(pos, inert));
    CHECK_FALSE(here.is_flammable(pos));
    const auto intensity = GENERATE(1, 2, 3);
    REQUIRE(here.add_field(pos, fuel, intensity));
    CHECK(here.is_flammable(pos));

    SECTION("firestarter") { firestarter_actor::resolve_firestarter_use(get_avatar(), pos); }
    SECTION("heat projectile") {
        auto shot = projectile{};
        shot.impact.add_damage(DT_HEAT, 1);
        here.shoot(pos, pos, shot, false);
    }
    SECTION("mixed combustible fields") {
        const auto other_fuel =
            fuel == field_type_id("test_fd_flammable")
                ? field_type_id("fd_fuel")
                : field_type_id("test_fd_flammable");
        REQUIRE(here.add_field(pos, other_fuel, intensity));
        firestarter_actor::resolve_firestarter_use(get_avatar(), pos);
        CHECK(here.get_field(pos, other_fuel) == nullptr);
    }

    CHECK(here.get_field(pos, fuel) == nullptr);
    CHECK(here.get_field(pos, inert) != nullptr);
    const auto* fire = here.get_field(pos, fd_fire);
    REQUIRE(fire != nullptr);
    CHECK(fire->get_field_intensity() == std::max(2, intensity));
    CHECK(fire->get_field_age() == -10_minutes * intensity);
}

TEST_CASE("bubble_guard_frees_other_dimension_submap_at_bubble_position") {
    // Checks that unload_omt and save with delete free a submap from another dimension at a reality
    // bubble position. The reality bubble is in the primary dimension, so it holds no submap of
    // "unload_omt_test_dim". Freeing the "unload_omt_test_dim" submap at the bubble origin must
    // log no error and remove it from memory.
    clear_all_state();

    static const dimension_id dim_id("unload_omt_test_dim");
    auto& buffer = MAPBUFFER_REGISTRY.get(dim_id);
    const auto cleanup = on_out_of_scope([&]() { MAPBUFFER_REGISTRY.unload_dimension(dim_id); });
    const auto sm_pos = g->m.get_abs_sub() + tripoint_rel_sm(0, 0, 0);
    REQUIRE(g->m.inbounds(sm_pos));
    auto* const sm = add_absolute_test_submap(buffer, sm_pos, ter_id("t_rock"));
    REQUIRE(sm != nullptr);
    // save() frees uniform submaps without writing them to disk.
    sm->is_uniform = true;

    const auto errors = capture_debugmsg_during([&]() {
        SECTION("unload_omt") { buffer.unload_omt(project_to<coords::omt>(sm_pos), false); }
        SECTION("save with delete") { buffer.save(true, false, false); }
    });

    CHECK(errors.empty());
    CHECK(buffer.lookup_submap_in_memory(sm_pos) == nullptr);
}

TEST_CASE("clear_map_moves_load_region_to_bubble", "[map]") {
    // Checks that clear_map puts the load region back on the reality bubble after a test moves the
    // map with map::load. The region covers the bubble at origin O, then the map loads at
    // O + (mapsize, 0). After clear_map, the bubble center must be simulated, so later tests
    // process its items and do not evict its submaps.
    clear_all_state();
    auto& m = get_map();
    const auto old_abs_sub = m.get_abs_sub();
    const auto had_region = m.has_active_load_region();
    const auto bubble_size = point_rel_sm(g_mapsize, g_mapsize);
    const auto cleanup = on_out_of_scope([&]() {
        m.load(old_abs_sub, true);
        clear_map();
        if (!had_region) { m.release_active_load_region(); }
    });
    m.update_active_load_region(old_abs_sub, old_abs_sub + bubble_size);

    m.load(old_abs_sub + point_rel_sm(m.getmapsize(), 0), true);
    clear_map();

    const auto center = m.get_abs_sub() + point_rel_sm(g_mapsize / 2, g_mapsize / 2);
    CHECK(submap_loader.is_simulated(m.get_bound_dimension(), center));
    // Test processes start with a MAPSIZE map, which is larger than g_mapsize. Retained submaps
    // outside the region can be evicted while the map still uses them.
    const auto corner = m.get_abs_sub() + point_rel_sm(m.getmapsize() - 1, m.getmapsize() - 1);
    CHECK(submap_loader.is_simulated(m.get_bound_dimension(), corner));
}

TEST_CASE("map_shift_load_region_covers_the_whole_map", "[map]") {
    // Checks that the load region covers the whole map after the avatar moves to another submap.
    // Test processes start with a MAPSIZE map, which is larger than g_mapsize. With a MAPSIZE map
    // and an active load region, the avatar moves from (60, 60) to (10, 10), so update_map shifts
    // the map. Then the far corner of the map must be simulated, or its retained submaps can be
    // evicted while the map uses them.
    clear_all_state();
    auto& m = get_map();
    auto& you = get_avatar();
    const auto old_position = you.abs_pos();
    const auto old_size = m.getmapsize();
    const auto old_abs_sub = m.get_abs_sub();
    const auto had_region = m.has_active_load_region();
    // Turn off the lazy border. update_map makes a lazy border request, and
    // release_active_load_region keeps it. A kept request covers no simulated region, so later
    // tests see unsimulated submaps.
    const auto restore_lazy_border = restore_on_out_of_scope(lazy_border_enabled);
    lazy_border_enabled = false;
    const auto cleanup = on_out_of_scope([&]() {
        you.setpos(old_position);
        m.resize(old_size);
        m.load(old_abs_sub, false);
        clear_map();
        if (!had_region) {
            m.release_active_load_region();
            // update_map ran submap_loader.update(), so clear its caches of the released region.
            submap_loader.drain_lazy_loads();
            submap_loader.flush_prev_desired();
        }
    });
    m.resize(MAPSIZE);
    m.load(old_abs_sub, false);
    REQUIRE(m.getmapsize() > g_mapsize);
    m.update_active_load_region(old_abs_sub, old_abs_sub + point_rel_sm(MAPSIZE, MAPSIZE));

    you.setpos(tripoint_bub_ms{10, 10, 0});

    const auto corner = m.get_abs_sub() + point_rel_sm(m.getmapsize() - 1, m.getmapsize() - 1);
    CHECK(submap_loader.is_simulated(m.get_bound_dimension(), corner));
}

/// Checks that walking on rubble can hurt the right foot.
/// Each step on ROUGH furniture gives each bare foot a 1 in 5 chance of 1 cut damage.
/// A foot has no HP of its own, so the damage goes to the leg on the same side.
/// The test walks 100 steps between two f_rubble tiles and expects HP loss on both legs.
/// The chance that one leg stays unhurt is 0.8^100 (about 1 in 5 billion).
/// Before the fix, the player took the right foot damage on the left leg.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/6692
TEST_CASE("hurts_both_legs_when_walking_on_rubble", "[map]") {
    clear_all_state();
    auto& here = get_map();
    auto& you = get_avatar();
    const auto first = tripoint_bub_ms(60, 60, 0);
    const auto second = first + tripoint_rel_ms::east();
    here.furn_set(first, furn_str_id("f_rubble"));
    here.furn_set(second, furn_str_id("f_rubble"));
    const auto leg_l = bodypart_id("leg_l");
    const auto leg_r = bodypart_id("leg_r");
    const auto full_hp = you.get_part_hp_cur(leg_r);
    REQUIRE(you.get_part_hp_cur(leg_l) == full_hp);

    for (auto i = 0; i < 100; i++) { g->place_player(i % 2 == 0 ? second : first); }

    CHECK(you.get_part_hp_cur(leg_l) < full_hp);
    CHECK(you.get_part_hp_cur(leg_r) < full_hp);
}

/// Checks that machinery and lab gate winches have a flat roof as "roof", like doors and consoles.
/// Map post-processing puts the "roof" terrain of each tile on the open tile above it.
/// Without a "roof", the player saw holes over these tiles on the top floor of a lab tower.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/8147
TEST_CASE("puts_a_roof_over_machinery_and_lab_winches", "[map]") {
    for (const auto* id :
         {"t_machinery_electronic", "t_machinery_light", "t_machinery_heavy", "t_machinery_old",
          "t_gates_control_concrete_lab", "t_gates_control_brick_lab", "t_gates_control_metal_lab",
          "t_gates_mech_control_lab"}) {
        CAPTURE(id);
        CHECK(ter_str_id(id)->roof == ter_str_id("t_flat_roof"));
    }
}

/// Checks that burning an item leaves burn products in proportion to the burned mass.
/// Wood gives 0.018 of its mass as 1 g ash charges. Steel gives all of its mass as 50 g scrap
/// charges. Superalloy gives all of its mass as 600 g alloy sheets, which are separate items.
/// Before the fix, any mass gave one default stack (100 ash, 1 scrap) or one sheet.
/// The test burns a 1.7 kg stick, a 30 kg log, a 1 kg steel lump and a 4.8 kg ballistic plate.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/5561
TEST_CASE("scales_burn_products_with_burned_mass", "[map][fire]") {
    const auto burn = [](const char* id) {
        const auto& fuel = *item::spawn_temporary(id);
        auto out = std::vector<detached_ptr<item>>{};
        create_burnproducts(out, fuel, fuel.weight());
        return out;
    };
    const auto ash_charges = [&](const char* id) {
        auto total = 0;
        for (const auto& it : burn(id)) {
            REQUIRE(it->typeId() == itype_id("ash"));
            total += it->charges;
        }
        return total;
    };

    const auto stick_ash = ash_charges("stick");
    CHECK(stick_ash > 0);
    CHECK(stick_ash <= 30);
    CHECK(ash_charges("log") > 500);

    const auto scrap = burn("steel_lump");
    REQUIRE(scrap.size() == 1);
    CHECK(scrap.front()->typeId() == itype_id("scrap"));
    CHECK(scrap.front()->charges == 20);

    const auto sheets = burn("super_ballistic_plate");
    CHECK(sheets.size() == 8);
    CHECK(std::ranges::all_of(sheets, [](const auto& it) {
        return it->typeId() == itype_id("alloy_sheet");
    }));
}

/// Checks which field the player sees on a tile with several fields.
/// Add fd_toxic_gas and fd_smoke to one tile. Expect fd_toxic_gas as the displayed field.
/// Add fd_fire. Expect fd_fire. Remove fd_fire. Expect fd_toxic_gas again.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/1240
TEST_CASE("displays_fire_then_toxic_gas_over_smoke", "[map][field]") {
    auto fields = field{};
    REQUIRE(fields.add_field(fd_toxic_gas));
    REQUIRE(fields.add_field(fd_smoke));
    CHECK(fields.displayed_field_type() == fd_toxic_gas);
    REQUIRE(fields.add_field(fd_fire));
    CHECK(fields.displayed_field_type() == fd_fire);
    REQUIRE(fields.remove_field(fd_fire));
    CHECK(fields.displayed_field_type() == fd_toxic_gas);
}

/// Curses draws a field with the symbol `*` as a random symbol, also outside a redraw, for example
/// along a shrapnel line. Tiles does not. Turns tiles off, draws such a field east of the avatar in
/// a curses window, and checks that the game RNG does not change, so that both clients draw the
/// same game numbers.
TEST_CASE("draws_a_random_field_symbol_without_changing_the_game_rng", "[map][rng]") {
    clear_all_state();
    const auto restore_tiles = restore_on_out_of_scope(use_tiles);
    use_tiles = false;
    REQUIRE_FALSE(is_draw_tiles_mode());
    auto& here = get_map();
    const auto pos = get_avatar().bub_pos() + point_east;
    REQUIRE(here.add_field(pos, field_type_id("test_fd_random_symbol"), 1));
    const auto w = catacurses::newwin(3, 3, point_zero);
    // NOLINTNEXTLINE(cata-determinism)
    const auto engine = rng_get_engine();
    here.drawsq(w, pos, drawsq_params().center(pos));
    CHECK(rng_get_engine() == engine);
    here.remove_field(pos, field_type_id("test_fd_random_symbol"));
}

/// Tiles makes the map at the edge of the loaded area while it draws, in the presentation RNG
/// scope of the draw. Map generation and its Lua postprocess hooks must not draw from the
/// presentation engine, which is seeded from the clock. Adds one submap of an overmap tile 40
/// tiles away, so that the rest of that tile generates on this thread, and a hook that draws a
/// number. Defers the edge work for that tile, runs it in presentation scopes until the tile is
/// made, and expects the hook to run and the presentation engine unchanged.
TEST_CASE("makes_the_deferred_map_border_without_the_presentation_rng", "[map][rng]") {
    clear_all_state();
    auto& buffer = MAPBUFFER;
    const auto omt = project_to<coords::omt>(get_avatar().abs_pos()) + tripoint_rel_omt(40, 40, 0);
    const auto sm_pos = project_to<coords::sm>(omt);
    auto loader = submap_load_manager{};
    auto handle = load_request_handle{};
    auto& state = *DynamicDataLoader::get_instance().lua;
    auto hooks = state.lua["game"]["hooks"].get<sol::table>();
    const auto previous_hooks = hooks["on_mapgen_postprocess"].get<sol::object>();
    auto hook_calls = 0;
    auto mapgen_hooks = state.lua.create_table();
    mapgen_hooks[1] = [&](sol::table /*params*/) {
        rng(0, 9);
        ++hook_calls;
    };
    hooks["on_mapgen_postprocess"] = mapgen_hooks;
    refresh_mapgen_postprocess_hook_presence(state);
    const auto cleanup = on_out_of_scope([&]() {
        hooks["on_mapgen_postprocess"] = previous_hooks;
        refresh_mapgen_postprocess_hook_presence(state);
        loader.release_load(handle);
        loader.drain_lazy_loads();
        for (auto z = -OVERMAP_DEPTH; z <= OVERMAP_HEIGHT; ++z) {
            buffer.unload_omt({omt.xy(), z}, false);
        }
    });
    REQUIRE(add_absolute_test_submap(buffer, sm_pos, ter_id("t_fragile_floor")) != nullptr);
    handle = loader.request_load(
        load_request_source::lazy_border, buffer.get_dimension_id(), sm_pos.xy(),
        sm_pos.xy() + point_rel_sm(1, 1));
    // NOLINTNEXTLINE(cata-determinism)
    const auto presentation = rng_gfx_engine();
    // Each pass starts a few of the jobs, one per z-level of the tile.
    for (auto pass = 0; pass < 100 && !buffer.lookup_submap_in_memory(sm_pos + point_east);
         ++pass) {
        loader.update(true);
        REQUIRE(loader.has_deferred_lazy_border_work());
        const auto scope = rng_scope(rng_gfx_engine());
        loader.process_deferred_lazy_border_work();
    }
    REQUIRE(buffer.lookup_submap_in_memory(sm_pos + point_east) != nullptr);
    CHECK(hook_calls > 0);
    CHECK(rng_gfx_engine() == presentation);
}

/// The map of an overmap tile must not depend on the game RNG, because the lazy map edge makes it
/// on a worker or while tiles draws, and the main thread makes it at another time in curses. The
/// test tile has two mapgen variants with other floors and 20 walls at random places. Makes the
/// tile with game engine seed 1, then with seed 2 and worker_safe set as lazy jobs ask, and checks
/// that both maps have the same terrain.
TEST_CASE("makes_the_same_map_for_a_tile_with_any_game_rng", "[map][rng]") {
    clear_all_state();
    const auto restore_mapgen = restore_on_out_of_scope(disable_mapgen);
    disable_mapgen = false;
    const auto restore_rng = restore_on_out_of_scope(rng_get_engine());
    auto& buffer = MAPBUFFER;
    const auto omt = project_to<coords::omt>(get_avatar().abs_pos()) + tripoint_rel_omt(50, 50, 0);
    const auto sm_pos = project_to<coords::sm>(omt);
    auto& overmaps = get_overmapbuffer(buffer.get_dimension_id());
    const auto old_terrain = overmaps.ter(omt);
    const auto cleanup = on_out_of_scope([&]() {
        buffer.unload_omt(omt, false);
        overmaps.ter_set(omt, old_terrain);
    });
    overmaps.ter_set(omt, oter_id("test_random_map"));
    const auto make = [&](const unsigned int engine_seed, const bool worker_safe) {
        buffer.unload_omt(omt, false);
        rng_set_engine_seed(engine_seed);
        REQUIRE(buffer.generate_omt(omt, {.worker_safe = worker_safe, .selected_mapgen = nullptr})
                    .is_generated());
        auto terrain = std::vector<ter_id>{};
        for (const auto offset : {point_zero, point_east, point_south, point_south_east}) {
            const auto* const sm = buffer.lookup_submap_in_memory(sm_pos + offset);
            REQUIRE(sm != nullptr);
            for (auto x = 0; x < SEEX; ++x) {
                for (auto y = 0; y < SEEY; ++y) { terrain.push_back(sm->get_ter({x, y})); }
            }
        }
        return terrain;
    };
    CHECK(make(1, false) == make(2, true));
}

/// The tiles of one placement of an overmap special share its mapgen arguments, and the first
/// tile to generate draws them. Which tile is first depends on the thread and the client. The
/// special test_special_args has tiles A and B, and the mapgen of A has 2 parameters with 8
/// terrains each. The test places the special in a new overmap, makes A then B, then does the same
/// with B first. It checks that both orders give B the same arguments.
TEST_CASE("gives_the_tiles_of_a_special_the_same_arguments_in_any_order", "[map][rng]") {
    clear_all_state();
    const auto restore_mapgen = restore_on_out_of_scope(disable_mapgen);
    disable_mapgen = false;
    auto& buffer = MAPBUFFER;
    auto& overmaps = get_overmapbuffer(buffer.get_dimension_id());
    const auto a = project_to<coords::omt>(get_avatar().abs_pos()) + tripoint_rel_omt(50, 54, 0);
    const auto b = a + tripoint_east;
    const auto unload = [&] {
        buffer.unload_omt(a, false);
        buffer.unload_omt(b, false);
    };
    const auto cleanup = on_out_of_scope([&]() {
        unload();
        overmaps.clear();
    });
    const auto args_of_b = [&](const tripoint_abs_omt& first, const tripoint_abs_omt& second) {
        unload();
        overmaps.clear();
        REQUIRE(overmaps.place_special(
            *overmap_special_id("test_special_args"), a, om_direction::type::north, false, true));
        REQUIRE(buffer.generate_omt(first, {}).is_generated());
        REQUIRE(buffer.generate_omt(second, {}).is_generated());
        const auto* const args = overmaps.mapgen_args(b);
        REQUIRE(args != nullptr);
        REQUIRE(args->has_value());
        return (*args)->map;
    };
    const auto a_first = args_of_b(a, b);
    CHECK(a_first.size() == 2);
    CHECK(args_of_b(b, a) == a_first);
}

/// A Lua postprocess hook runs right after mapgen on the main thread, or later from a queue, and
/// the path depends on the client and the thread that makes the tile. Both runs must draw the same
/// numbers. Adds a hook that draws a number, makes the test tile once with the hook run at once
/// and once with the hook queued and run after, and checks that both draws are equal.
TEST_CASE("gives_a_postprocess_hook_the_same_numbers_on_either_path", "[map][rng][lua]") {
    clear_all_state();
    const auto restore_mapgen = restore_on_out_of_scope(disable_mapgen);
    disable_mapgen = false;
    auto& buffer = MAPBUFFER;
    const auto omt = project_to<coords::omt>(get_avatar().abs_pos()) + tripoint_rel_omt(52, 50, 0);
    auto& overmaps = get_overmapbuffer(buffer.get_dimension_id());
    const auto old_terrain = overmaps.ter(omt);
    auto& state = *DynamicDataLoader::get_instance().lua;
    auto hooks = state.lua["game"]["hooks"].get<sol::table>();
    const auto previous_hooks = hooks["on_mapgen_postprocess"].get<sol::object>();
    auto draws = std::vector<int>{};
    auto mapgen_hooks = state.lua.create_table();
    mapgen_hooks[1] = [&](sol::table /*params*/) { draws.push_back(rng(0, 1000000000)); };
    hooks["on_mapgen_postprocess"] = mapgen_hooks;
    refresh_mapgen_postprocess_hook_presence(state);
    const auto cleanup = on_out_of_scope([&]() {
        hooks["on_mapgen_postprocess"] = previous_hooks;
        refresh_mapgen_postprocess_hook_presence(state);
        buffer.unload_omt(omt, false);
        overmaps.ter_set(omt, old_terrain);
    });
    overmaps.ter_set(omt, oter_id("test_random_map"));
    REQUIRE(buffer.generate_omt(omt, {.defer_postprocess_hooks = false, .selected_mapgen = nullptr})
                .is_generated());
    buffer.unload_omt(omt, false);
    REQUIRE(buffer.generate_omt(omt, {.defer_postprocess_hooks = true, .selected_mapgen = nullptr})
                .is_generated());
    run_deferred_mapgen_hooks();
    REQUIRE(draws.size() == 2);
    CHECK(draws[0] == draws[1]);
}
