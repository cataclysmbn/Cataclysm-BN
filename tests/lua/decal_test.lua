---@type Map
local target = test_data.target
---@type TripointBubMs
local pos = test_data.pos

test_data.added_default = target:add_decal_at(pos, "lua_ground")
test_data.added_top = target:add_decal_at(pos, "lua_top", DecalLayer.ABOVE_ALL)
test_data.added_again = target:add_decal_at(pos, "lua_ground", DecalLayer.GROUND)

local found = target:get_decals_at(pos)
test_data.count = #found
test_data.first_id = found[1].tile_id
test_data.first_is_ground = found[1].layer == DecalLayer.GROUND
test_data.second_id = found[2].tile_id
test_data.second_is_top = found[2].layer == DecalLayer.ABOVE_ALL

test_data.added_options = target:add_decal_at(
	pos,
	"lua_options",
	DecalLayer.ABOVE_FURNITURE,
	{ offset_x = 5, offset_y = -3.2, rotation = -90, tint = "#ff0000" }
)
local with_options = target:get_decals_at(pos)[2]
test_data.options_x = with_options.offset_x
test_data.options_y = with_options.offset_y
test_data.options_rotation = with_options.rotation
test_data.options_tint = with_options.tint
test_data.bad_rotation = target:add_decal_at(pos, "lua_bad", nil, { rotation = 30 })
test_data.bad_offset = target:add_decal_at(pos, "lua_bad", nil, { offset_x = "left" })
test_data.huge_offset = target:add_decal_at(pos, "lua_bad", nil, { offset_y = 1e300 })
test_data.bad_tint = target:add_decal_at(pos, "lua_bad", nil, { tint = "not a color" })
test_data.bad_hex = target:add_decal_at(pos, "lua_bad", nil, { tint = "#gg0000" })
test_data.short_hex = target:add_decal_at(pos, "lua_bad", nil, { tint = "#12345" })
test_data.random_tint = target:add_decal_at(pos, "lua_bad", nil, { tint = "!red" })
test_data.unknown_option = target:add_decal_at(pos, "lua_bad", nil, { rotate = 90 })
test_data.options_as_layer = target:add_decal_at(pos, "lua_bad", { rotation = 90 })
test_data.bad_layer = target:add_decal_at(pos, "lua_bad", 99)
-- A misspelled layer name is nil. It must not mean "all layers".
test_data.cleared_misspelled = target:clear_decals_at(pos, DecalLayer.GRUOND)
test_data.removed_misspelled = target:remove_decal_at(pos, "lua_ground", DecalLayer.GRUOND)
test_data.count_after_bad = #target:get_decals_at(pos)
target:remove_decal_at(pos, "lua_options")

test_data.removed_wrong_layer = target:remove_decal_at(pos, "lua_top", DecalLayer.GROUND)
test_data.removed_top = target:remove_decal_at(pos, "lua_top")
target:add_decal_at(pos, "lua_items", DecalLayer.ABOVE_ITEMS)
test_data.cleared_items = target:clear_decals_at(pos, DecalLayer.ABOVE_ITEMS)
test_data.cleared_rest = target:clear_decals_at(pos)
test_data.count_after_clear = #target:get_decals_at(pos)
target:add_decal_at(pos, "lua_kept", DecalLayer.ABOVE_VEHICLES)
