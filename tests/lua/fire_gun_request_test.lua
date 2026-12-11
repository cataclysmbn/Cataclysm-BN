---@type Avatar
local you = test_data.you
---@type Item
local gun = you:wielded_items()[1]

local ammo_before = gun:ammo_remaining()
local moves_before = you:get_moves()
test_data.fired = you:fire_gun({ target = test_data.target, shots = test_data.shots })
test_data.ammo_used = ammo_before - gun:ammo_remaining()
test_data.moves_spent = moves_before - you:get_moves()
