---@type Creature
local target = test_data.target

test_data.none_before = target:get_sprite_override() == nil
target:set_sprite_override("mon_zombie_dog")
test_data.after_set = target:get_sprite_override()
test_data.value_after_set = target:get_value("sprite_override")
target:clear_sprite_override()
test_data.none_after_clear = target:get_sprite_override() == nil
target:set_sprite_override("mon_zombie_child")
target:set_sprite_override("")
test_data.none_after_empty = target:get_sprite_override() == nil
