test_data.calls = ""

game.add_hook("on_construction_complete", function(params) test_data.calls = test_data.calls .. "hook," end)
game.add_hook("on_construction_fail", function(params) test_data.calls = test_data.calls .. "fail_hook," end)

game.construction_functions["constr_shallow_grave"] = {
  on_complete = function(params)
    local map = gapi.get_map()
    test_data.calls = test_data.calls .. "specific,"
    test_data.construction = params.construction:str()
    test_data.pos_matches = params.pos == test_data.expected_pos
    test_data.terrain = map:get_ter_at(params.pos):str_id():str()
    test_data.item_count = #map:get_items_at(params.pos)
    test_data.builder = params.char:get_name()
  end,
}

game.construction_functions["constr_pit"] = {
  on_complete = function(params) test_data.calls = test_data.calls .. "other," end,
}

for _, id in ipairs({ "constr_mine_downstair", "constr_deconstruct" }) do
  game.construction_functions[id] = {
    on_complete = function(params) test_data.calls = test_data.calls .. "specific," end,
    on_fail = function(params)
      test_data.calls = test_data.calls .. "fail_specific,"
      test_data.construction = params.construction:str()
      test_data.pos_matches = params.pos == test_data.expected_pos
      test_data.terrain = gapi.get_map():get_ter_at(params.pos):str_id():str()
      test_data.builder = params.char:get_name()
    end,
  }
end
