---@type Avatar
local you = test_data.you
---@type Item
local gun = you:wielded_items()[1]
---@type Item
local club = test_data.club
---@type TripointBubMs
local target = test_data.target

you.recoil = 600
test_data.recoil_written = you.recoil
test_data.aim_per_move = you:aim_per_move(gun, you.recoil)
test_data.can_fire = you:can_fire_weapon(gun)

local ammo_before = gun:ammo_remaining()
local moves_before = you:get_moves()
test_data.shots_fired = you:fire_gun({ target = target })
test_data.ammo_used = ammo_before - gun:ammo_remaining()
test_data.moves_spent = moves_before - you:get_moves()

test_data.non_gun_shots = you:fire_gun({ target = target, gun = club })

gun:ammo_unset()
test_data.empty_sufficient = gun:ammo_sufficient()
test_data.empty_shots = you:fire_gun({ target = target })

you:reload()
test_data.reload_started = you:get_activity() ~= nil
