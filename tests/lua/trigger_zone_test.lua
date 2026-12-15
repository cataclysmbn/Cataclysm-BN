test_data.calls = ""

---@param text string
local record = function(text) test_data.calls = test_data.calls .. text .. "," end

game.add_hook("on_character_enter_trigger_zone", function(params) record("hook enter " .. params.zone.id) end)
game.add_hook("on_character_exit_trigger_zone", function(params) record("hook exit " .. params.zone.id) end)

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_ENTER"] = function(params)
  record("enter " .. params.zone.id)
  test_data.who = params.char:get_name()
  test_data.inside = params.zone:contains(params.pos)
  if test_data.on_enter then test_data.on_enter(params) end
end

---@param params TriggerZoneParams
game.trigger_zone_functions["TEST_EXIT"] = function(params) record("exit " .. params.zone.id) end

---@param x integer
---@param y? integer
---@param z? integer
test_data.at = function(x, y, z) return test_data.origin + TripointRelMs.new(x, y or 0, z or 0) end

---@param id string
---@param x integer
---@param width integer
test_data.add = function(id, x, width)
  gapi.add_trigger_zone({ id = id, shape = "rect", pos = test_data.at(x), width = width, height = 3 })
end
