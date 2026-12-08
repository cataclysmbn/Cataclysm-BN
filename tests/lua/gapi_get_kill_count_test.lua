local you = gapi.get_avatar()
local zombie, dog = MonsterTypeId.new("mon_zombie"), MonsterTypeId.new("mon_dog")
local ZOMBIE, HUMAN = SpeciesTypeId.new("ZOMBIE"), SpeciesTypeId.new("HUMAN")

test_data.zombie = gapi.get_kill_count({ who = you, mon_ids = { zombie } })
test_data.zombie_and_dog = gapi.get_kill_count({ who = you, mon_ids = { zombie, dog } })
test_data.zombie_species = gapi.get_kill_count({ who = you, species_ids = { ZOMBIE } })
test_data.zombie_and_human_species = gapi.get_kill_count({ who = you, species_ids = { ZOMBIE, HUMAN } })
test_data.zombie_both_lists = gapi.get_kill_count({ who = you, mon_ids = { zombie }, species_ids = { ZOMBIE } })
test_data.zombie_listed_twice = gapi.get_kill_count({ who = you, mon_ids = { zombie, zombie } })
test_data.no_ids = gapi.get_kill_count({ who = you })
test_data.misspelled_key = gapi.get_kill_count({ who = you, mon_id = { zombie } })

---@param opts table
local function error_of(opts)
  local ok, err = pcall(gapi.get_kill_count, opts)
  return ok and "no error" or tostring(err)
end

test_data.error_without_who = error_of({ mon_ids = { zombie } })
test_data.error_with_number_who = error_of({ who = 5, mon_ids = { zombie } })
test_data.error_with_single_id = error_of({ who = you, mon_ids = zombie })
test_data.error_with_number_ids = error_of({ who = you, species_ids = 5 })
test_data.error_with_string_ids = error_of({ who = you, mon_ids = { "mon_zombie" } })
