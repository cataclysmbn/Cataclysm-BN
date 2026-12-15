#include "catalua_hooks.h"
#include "catalua/catalua_impl.h"

namespace cata
{

constexpr auto hook_names = std::array
{
    "on_character_consume",
    "on_character_death",
    "on_character_display_skill_action",
    "on_character_display_skill_info",
    "on_character_effect",
    "on_character_effect_added",
    "on_character_effect_removed",
    "on_character_enter_trigger_zone",
    "on_character_exit_trigger_zone",
    "on_character_get_consume_values",
    "on_character_reset_stats",
    "on_character_try_consume",
    "on_character_try_move",
    "on_character_try_wear",
    "on_character_try_takeoff",
    "on_character_item_takeoff",
    "on_character_item_wear",
    "on_character_wield",
    "on_character_unwield",
    "on_character_wake_up",
    "on_construction_complete",
    "on_construction_fail",
    "on_control_npc",
    "on_craft_result",
    "on_creature_attacked_by_character",
    "on_creature_blocked",
    "on_creature_do_turn",
    "on_creature_dodged",
    "on_creature_loaded",
    "on_creature_melee_attacked",
    "on_creature_performed_technique",
    "on_creature_spawn",
    "on_dialogue_end",
    "on_dialogue_option",
    "on_dialogue_start",
    "on_elevator_try_use",
    "on_explosion_start",
    "on_game_load",
    "on_game_save",
    "on_game_started",
    "on_make_mapgen_factory_list",
    "on_mapgen_postprocess",
    "on_mission_end",
    "on_mission_start",
    "on_mon_death",
    "on_mon_effect",
    "on_mon_effect_added",
    "on_mon_effect_removed",
    "on_monster_do_turn",
    "on_monster_get_examine_menu_entries",
    "on_monster_loaded",
    "on_monster_examine_menu_entry",
    "on_monster_spawn",
    "on_monster_tame",
    "on_monster_try_evolve",
    "on_monster_try_move",
    "on_npc_do_turn",
    "on_npc_interaction",
    "on_npc_loaded",
    "on_npc_spawn",
    "on_npc_try_move",
    "on_player_try_move",
    "on_shoot",
    "on_spell_try_cast",
    "on_spell_cast",
    "on_throw",
    "on_try_monster_interaction",
    "on_try_npc_interaction",
    "on_weather_changed",
    "on_weather_updated",
};

void define_hooks( lua_state &state )
{
    sol::state &lua = state.lua;
    sol::table hooks = lua.create_table();

    // Main game data table
    sol::table gt = lua.globals()["game"];
    gt["hooks"] = hooks;

    for( const auto &hook : hook_names ) {
        hooks[hook] = lua.create_table();
    }
}

} // namespace cata
