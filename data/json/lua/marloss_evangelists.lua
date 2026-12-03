-- Dialogue callbacks for the Marloss evangelists (Collective Center).
-- Ports the run_eocs dialogue effects of DDA PR #89701 (Tarius Indigo):
-- EOC_MARLOSS_BERRY_CONSUME and EOC_MARLOSS_REJECTION from
-- data/json/effects_on_condition/comestible_eocs/marloss.json.
-- BN has no effect_on_condition system; the responses in
-- data/json/npcs/marloss/MARLOSS_5_Tarius_Indigo.json route here via
-- game.dialogue_functions instead.

local marloss_evangelists = {}

local itype_marloss_berry = ItypeId.new("marloss_berry")

local trait_marloss = MutationBranchId.new("MARLOSS")
local trait_marloss_blue = MutationBranchId.new("MARLOSS_BLUE")
local trait_marloss_yellow = MutationBranchId.new("MARLOSS_YELLOW")
local trait_marloss_avoid = MutationBranchId.new("MARLOSS_AVOID")

---DDA EOC_MARLOSS_BERRY_CONSUME: Tarius force-feeds a Marloss berry.
---Invoking the berry's use action runs the MARLOSS use action (lua/mycus.lua),
---BN's equivalent of the EOC consumption chain (including the MARLOSS_AVOID and
---THRESH_MYCUS guards, the consumes_marloss_item event and spore spawning).
---@param params DialogueFunctionsParams
function marloss_evangelists.tarius_force_feed(params)
  local you = gapi.get_avatar()
  local berry = gapi.create_item(itype_marloss_berry, 1)
  berry:invoke_at(you:bub_pos())
end

---DDA EOC_MARLOSS_REJECTION: force-feeding a character that already crossed a
---mutation threshold ends in a violent full-body rejection.
---@param params DialogueFunctionsParams
function marloss_evangelists.tarius_rejection(params)
  local you = gapi.get_avatar()
  gapi.add_msg(
    MsgType.bad,
    locale.gettext(
      "You feel a familiar warmth, but suddenly it surges into an excruciating burn as you convulse, vomiting, and black out…"
    )
  )
  you:set_pain(90)
  you:hurtall(40 + gapi.rng(0, 25), nil, false)
  you:vomit()
  you:fall_asleep(TimeDuration.from_seconds(36000 - 60 * you:get_int()))
  you:unset_mutation(trait_marloss)
  you:unset_mutation(trait_marloss_blue)
  you:unset_mutation(trait_marloss_yellow)
  you:set_mutation(trait_marloss_avoid)
end

game.dialogue_functions["TALK_MARLOSS_EVAN_TARIUS_MARLOSS_1b"] = marloss_evangelists.tarius_force_feed
game.dialogue_functions["TALK_MARLOSS_EVAN_TARIUS_MARLOSS_1c"] = marloss_evangelists.tarius_rejection

return marloss_evangelists
