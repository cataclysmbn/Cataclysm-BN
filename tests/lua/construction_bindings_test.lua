local id = ConstructionId.new("constr_shallow_grave")
local grave = id:obj()

-- Ids
test_data.id_matches = grave.id == id
test_data.id_valid = id:is_valid()
test_data.int_id_round_trip = id:int_id():str_id() == id
test_data.bad_id_valid = ConstructionId.new("constr_does_not_exist"):is_valid()
test_data.group_matches = grave.group == ConstructionGroupId.new("dig_shallow_grave")
test_data.category_matches = grave.category == ConstructionCategoryId.new("DIG")

-- Group and category types
test_data.group_id = grave.group:obj().id:str()
test_data.group_name = grave.group:obj():name()
test_data.category_id = grave.category:obj().id:str()
test_data.category_name = grave.category:obj():name()

-- Construction fields
test_data.post_terrain = grave.post_terrain:str()
test_data.pre_terrain_valid = grave.pre_terrain:is_valid()
test_data.post_furniture_valid = grave.post_furniture:is_valid()
test_data.byproduct_item_group = grave.byproduct_item_group
test_data.pre_note = grave.pre_note
test_data.minutes = grave.time:to_minutes()
test_data.on_display = grave.on_display
test_data.dark_craftable = grave.dark_craftable
test_data.needs_diggable = grave.needs_diggable
test_data.vehicle_start = grave.vehicle_start
test_data.blacklisted = grave:is_blacklisted()
test_data.has_requirements = not grave:get_requirements():is_empty()

---@param flags any
---@return string
local function join_flags(flags)
  local out = {}
  for _, flag in pairs(flags) do
    table.insert(out, flag)
  end
  return table.concat(out, ",")
end
test_data.pre_flags = join_flags(grave.pre_flags)
test_data.post_flags = join_flags(grave.post_flags)
test_data.deny_flags = join_flags(grave.deny_flags)

test_data.skill_count = 0
for skill, level in pairs(grave.required_skills) do
  test_data.skill_count = test_data.skill_count + 1
  test_data.skill = skill:str()
  test_data.skill_level = level
end

-- Loaded data must not change from Lua
test_data.member_write_ok = pcall(function() grave.on_display = false end)
test_data.prop_write_ok = pcall(function() grave.pre_note = "changed" end)
pcall(function() grave.post_flags:clear() end)
pcall(function() grave.required_skills:clear() end)
