local you = gapi.get_avatar()

---@param params LuaActivityCallbackParams
game.activity_functions["TEST_TARGETS"] = function(params)
  local targets = params.activity.targets
  test_data.finish_count = #targets
  test_data.finish_type = targets[1]:get_mtype():str()
end

you:assign_lua_activity({
  type = ActivityTypeId.new(test_data.type),
  duration = TimeDuration.from_turns(0),
  targets = { test_data.target },
  on_finish = test_data.use_callback and "TEST_TARGETS" or nil,
})
test_data.assigned_count = #you:get_activity().targets
