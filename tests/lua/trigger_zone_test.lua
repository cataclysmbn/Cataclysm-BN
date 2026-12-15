test_data.calls = ""

---@param text string
local record = function(text) test_data.calls = test_data.calls .. text .. "," end

game.add_hook("on_character_enter_trigger_zone", function(params)
  record("hook " .. params.zone.id)
  if test_data.on_hook then test_data.on_hook(params) end
end)
game.add_hook("on_character_exit_trigger_zone", function(params) record("hook exit " .. params.zone.id) end)

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_ENTER"] = function(params)
  record("enter " .. params.zone.id)
  if test_data.on_enter then test_data.on_enter(params) end
end

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_EXIT"] = function(params) record("exit " .. params.zone.id) end

---@param id string
---@param x integer
---@param width integer
test_data.add = function(id, x, width)
  local pos = test_data.origin + TripointRelMs.new(x, 0, 0)
  gapi.add_trigger_zone({ id = id, shape = "rect", pos = pos, width = width, height = 1 })
end

---@param params TriggerZoneParams
test_data.remove = function(params) gapi.remove_trigger_zone(params.zone.id, params.pos) end
---@param params TriggerZoneParams
test_data.erase = function(params) params.char:erase() end
