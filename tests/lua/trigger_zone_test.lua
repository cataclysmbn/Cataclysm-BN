test_data.calls = ""

---@param text string
local record = function(text) test_data.calls = test_data.calls .. text .. "," end

---@param params OnCharacterEnterTriggerZoneParams
local on_enter_hook = function(params)
  record("hook " .. params.zone.id:str())
  if test_data.on_hook then test_data.on_hook(params) end
end
game.add_hook("on_character_enter_trigger_zone", on_enter_hook)

---@param params OnCharacterExitTriggerZoneParams
local on_exit_hook = function(params) record("hook exit " .. params.zone.id:str()) end
game.add_hook("on_character_exit_trigger_zone", on_exit_hook)

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_ENTER"] = function(params)
  record("enter " .. params.zone.id:str())
  if test_data.on_enter then test_data.on_enter(params) end
end

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_EXIT"] = function(params) record("exit " .. params.zone.id:str()) end

---@param id string
---@param x integer
---@param width integer
test_data.add = function(id, x, width)
  local pos = test_data.origin + TripointRelMs.new(x, 0, 0)
  gapi.add_trigger_zone({ id = TriggerZoneId.new(id), shape = "rect", pos = pos, width = width, height = 1 })
end

---@param params TriggerZoneParams
test_data.remove = function(params) gapi.remove_trigger_zone(params.zone.id, params.pos) end
---@param params TriggerZoneParams
test_data.erase = function(params) params.char:erase() end
