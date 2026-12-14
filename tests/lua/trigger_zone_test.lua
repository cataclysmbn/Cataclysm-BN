test_data.calls = ""

---@param text string
local record = function(text) test_data.calls = test_data.calls .. text .. "," end

game.add_hook("on_character_enter_trigger_zone", function(params) record("hook enter " .. params.zone.id) end)
game.add_hook("on_character_exit_trigger_zone", function(params) record("hook exit " .. params.zone.id) end)

game.trigger_zone_functions["test_shared"] = {
  on_character_enter = function(params)
    record("enter " .. params.zone.id)
    test_data.who = params.char:get_name()
    test_data.inside = params.zone:contains(params.pos)
    if test_data.on_enter then test_data.on_enter(params) end
  end,
  on_character_exit = function(params)
    record("exit " .. params.zone.id)
    if test_data.on_exit then test_data.on_exit(params) end
  end,
}

---@param id string
---@param x integer
---@param width integer
test_data.add = function(id, x, width)
  local pos = test_data.origin + TripointRelMs.new(x, 0, 0)
  return gapi.add_trigger_zone({
    id = id,
    callback_id = "test_shared",
    shape = "rect",
    pos = pos,
    width = width,
    height = 3,
  })
end
