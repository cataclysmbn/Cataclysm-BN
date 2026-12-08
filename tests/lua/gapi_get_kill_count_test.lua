local avatar = gapi.get_avatar()

---@param opts table
local function count(opts)
  opts.who = avatar
  return gapi.get_kill_count(opts)
end

test_data.zombie = count({ mon_ids = { MonsterTypeId.new("mon_zombie") } })
test_data.zombie_and_dog = count({ mon_ids = { MonsterTypeId.new("mon_zombie"), MonsterTypeId.new("mon_dog") } })
test_data.zombie_species = count({ species_ids = { SpeciesTypeId.new("ZOMBIE") } })
test_data.zombie_both_lists = count({
  mon_ids = { MonsterTypeId.new("mon_zombie") },
  species_ids = { SpeciesTypeId.new("ZOMBIE") },
})
test_data.no_ids = count({})
test_data.ok_without_who = pcall(gapi.get_kill_count, { mon_ids = { MonsterTypeId.new("mon_zombie") } })
