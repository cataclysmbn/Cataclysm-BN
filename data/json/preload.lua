gdebug.log_info("bn: preloaded.")

local mod = game.mod_runtime[game.current_mod]
local storage = game.mod_storage[game.current_mod]

mod.storage = storage

-- itrap_functions must be registered during preload: reg_lua_icallback_actors
-- runs before main.lua and trap JSON resolves lua callbacks at load time.
require("lua/traps")

game.iuse_functions["VOLTMETER"] = function(...) return mod.voltmeter.menu(...) end
game.iuse_functions["sonar_scan"] = function(...) return mod.sonar_scan(...) end
---@param params ItemUseParams
game.iuse_functions["CORRUPTED_FILE"] = function(params) return mod.corrupted_file.open(params) end
game.iuse_functions["ARTIFACT_ANALYZER"] = function(...) return mod.artifact_analyzer.menu(...) end
game.iuse_functions["OBJ_VAR_VIEWER"] = function(...) return mod.item_var_viewer.menu(...) end
game.examine_functions["PLUMBING_SHOWER_EXAMINE"] = function(...) return mod.plumbing.examine_shower(...) end
game.examine_functions["PLUMBING_BATHTUB_EXAMINE"] = function(...) return mod.plumbing.examine_bathtub(...) end
game.activity_functions["PLUMBING_FINISH_WASH"] = function(...) return mod.plumbing.finish_wash(...) end
game.bionic_functions["bio_minirose"] = { on_activate = function(...) return mod.minirose.on_activate(...) end }

gapi.add_on_every_x_hook(TimeDuration.from_turns(1), function(...)
  if not mod.needs_trait_tick() then return end
  if mod.on_nyctophobia_tick then mod.on_nyctophobia_tick(...) end
  if mod.on_morale_traits_tick then mod.on_morale_traits_tick(...) end
end)

gapi.add_on_every_x_hook(TimeDuration.from_turns(300), function(...)
  if mod.on_clutter_intolerant_tick then mod.on_clutter_intolerant_tick(...) end
end)

for _, hook in ipairs({ "on_control_npc", "on_game_load", "on_game_started" }) do
  game.add_hook(hook, function() mod.forget_trait_tick() end)
end
game.add_hook("on_character_try_move", function(...) return mod.on_character_try_move(...) end)
game.add_hook("on_elevator_try_use", function(...) return mod.robofac.on_elevator_try_use(...) end)
game.add_hook("on_dialogue_end", function(...) return mod.robofac.authorize_hub01_after_dialogue(...) end)
game.add_hook("on_mission_end", function(...) return mod.robofac.authorize_hub01_after_mission(...) end)
game.add_hook("on_npc_spawn", function(...) return mod.robofac.authorize_hub01_security(...) end)
game.add_hook("on_npc_loaded", function(...) return mod.robofac.authorize_hub01_security(...) end)
game.add_hook("on_monster_spawn", function(...) return mod.robofac.authorize_hub01_turret(...) end)
game.add_hook("on_monster_loaded", function(...) return mod.robofac.authorize_hub01_turret(...) end)
game.add_hook("on_craft_result", function(...)
  mod.cooking.on_craft_result(...)
  mod.spray_can.on_craft_result(...)
end)
game.add_hook("on_explosion_start", function(...) return mod.nuclear_tear.on_explosion(...) end)
game.add_hook("on_character_death", function(...) return mod.minirose.on_character_death(...) end)
game.add_hook("on_character_try_wear", function(...) return mod.wool.on_character_try_wear(...) end)

-- Mapgen
game.mapgen_functions["slimepit"] = function(...) return mod.slimepit.draw(...) end
game.mapgen_functions["lab"] = function(...) return mod.lab.draw(...) end
game.mapgen_functions["lab_ice"] = function(...) return mod.lab.ice_draw(...) end

-- Enchanter
game.enchanter_can_use_on["cvd_machine"] = function(...) return mod.cvd_machine.can_use_on(...) end

game.add_hook("on_make_mapgen_factory_list", function(params)
  params.results:insert(#params.results + 1, "lab_1side")
  params.results:insert(#params.results + 1, "lab_4side")
  params.results:insert(#params.results + 1, "lab_4side_filler")
  params.results:insert(#params.results + 1, "lab_finale_1level")
  params.results:insert(#params.results + 1, "lab_1side_ice")
  params.results:insert(#params.results + 1, "lab_finale_1level_ice")
end)

game.examine_functions["ORE_SMELTER_EMPTY"] = function(...) return mod.ore_smelter.examine_empty(...) end
game.examine_functions["ORE_SMELTER_FULL"] = function(...) return mod.ore_smelter.examine_full(...) end

-- Mycus and Marloss (lua/mycus.lua)
game.iuse_functions["MARLOSS"] = function(...) return mod.mycus.use_marloss(...) end
game.iuse_functions["MARLOSS_SEED"] = function(...) return mod.mycus.use_marloss_seed(...) end
game.iuse_functions["MARLOSS_GEL"] = function(...) return mod.mycus.use_marloss_gel(...) end
game.iuse_functions["MYCUS"] = function(...) return mod.mycus.use_mycus(...) end
game.examine_functions["mycus_fungus"] = function(...) return mod.mycus.examine_fungus(...) end
game.examine_functions["mycus_flower_marloss"] = function(...) return mod.mycus.examine_flower_marloss(...) end
game.examine_functions["mycus_shrub_marloss"] = function(...) return mod.mycus.examine_shrub_marloss(...) end
game.examine_functions["mycus_tree_marloss"] = function(...) return mod.mycus.examine_tree_marloss(...) end
game.harvest_functions["mycus_fungal_seeds"] = function(...) return mod.mycus.harvest_fungal_seeds(...) end
game.harvest_functions["mycus_marloss_seed"] = function(...) return mod.mycus.harvest_marloss_seed(...) end
game.mutation_functions["M_FERTILE"] = { on_activate = function(...) return mod.mycus.activate_spores(...) end }
game.mutation_functions["M_BLOOM"] = { on_activate = function(...) return mod.mycus.activate_blossoms(...) end }
game.mutation_functions["M_PROVENANCE"] = {
  on_activate = function(...) return mod.mycus.activate_spores_and_blossoms(...) end,
}
game.add_hook("on_character_effect", function(...) return mod.mycus.on_character_effect(...) end)
