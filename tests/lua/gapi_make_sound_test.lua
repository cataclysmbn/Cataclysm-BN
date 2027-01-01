local pos = test_data.pos

---@param opts table
---@return table
local function with_defaults(opts)
  local result = { pos = pos, category = SoundCategory.alarm, description = "a beep" }
  for key, value in pairs(opts) do
    result[key] = value
  end
  return result
end

gapi.make_sound(with_defaults({ volume = Sound.from_decibel(60), sfx_id = "misc", sfx_variant = "beep" }))
gapi.make_sound(with_defaults({ tile_range = 20 }))
gapi.make_sound(with_defaults({ tile_range = 0 }))
gapi.make_sound(with_defaults({ volume = Sound.from_decibel(500) }))
gapi.make_sound(with_defaults({
  volume = Sound.from_decibel(60),
  category = SoundCategory.movement,
  source = gapi.get_avatar(),
}))
gapi.make_sound(with_defaults({ volume = Sound.from_decibel(60), source = test_data.monster }))
gapi.make_sound(with_defaults({ volume = Sound.from_decibel(60), sorce = 1 }))

---@param opts table
local function error_of(opts)
  local ok, err = pcall(gapi.make_sound, opts)
  return ok and "no error" or tostring(err)
end

local volume = Sound.from_decibel(60)
test_data.error_no_volume = error_of(with_defaults({}))
test_data.error_both_volumes = error_of(with_defaults({ volume = volume, tile_range = 20 }))
test_data.error_plain_volume = error_of(with_defaults({ volume = 60 }))
test_data.error_text_range = error_of(with_defaults({ tile_range = "far" }))
test_data.error_negative_range = error_of(with_defaults({ tile_range = -1 }))
test_data.error_nan_range = error_of(with_defaults({ tile_range = 0 / 0 }))
test_data.error_no_pos = error_of({ volume = volume, category = SoundCategory.alarm, description = "a beep" })
test_data.error_no_category = error_of({ pos = pos, volume = volume, description = "a beep" })
test_data.error_no_description = error_of({ pos = pos, volume = volume, category = SoundCategory.alarm })
test_data.error_bad_source = error_of(with_defaults({ volume = volume, source = 5 }))
