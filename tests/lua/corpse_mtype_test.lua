---@param corpse Item
local function read_type(corpse)
  local mt = corpse:get_mtype():obj()
  local blood = mt:get_blood_type()
  local species, species_count = {}, 0
  for _, id in pairs(mt:get_species()) do
    species[id:str()] = true
    species_count = species_count + 1
  end
  local materials, material_count = {}, 0
  for _, id in pairs(mt:get_materials()) do
    materials[id:str()] = true
    material_count = material_count + 1
  end
  local blood_item = mt:get_blood_item()
  local harvest = {}
  for _, entry in pairs(mt:get_harvest()) do
    local drop = entry:get_item()
    harvest[#harvest + 1] = {
      type = entry.type,
      item = drop and drop:str() or "none",
      group = entry:get_item_group() or "none",
      mass_ratio = entry.mass_ratio,
      base_min = entry:base_min(),
      base_max = entry:base_max(),
      scale_min = entry:scale_min(),
      scale_max = entry:scale_max(),
      max = entry.max,
    }
  end
  return {
    blood_item = blood_item and blood_item:str() or "none",
    harvest = harvest,
    harvest_count = #harvest,
    id = mt.id:str(),
    species = species,
    species_count = species_count,
    materials = materials,
    material_count = material_count,
    in_zombie = mt:in_species(SpeciesTypeId.new("ZOMBIE")),
    in_human = mt:in_species(SpeciesTypeId.new("HUMAN")),
    in_classic = mt:in_category("CLASSIC"),
    revives = mt:has_flag(MonsterFlag.REVIVES),
    flesh = mt:made_of(MaterialTypeId.new("flesh")),
    steel = mt:made_of(MaterialTypeId.new("steel")),
    hp = mt.hp,
    speed = mt.speed,
    size = mt.size,
    volume = mt.volume,
    weight = mt.weight,
    burn_into = mt.burn_into:str(),
    zombify_into = mt.zombify_into:str(),
    fungalize_into = mt.fungalize_into:str(),
    can_fungalize = mt.fungalize_into:is_valid(),
    blood = blood and blood:str() or "none",
    meat = mt:get_meat_itype():str(),
    description = mt:get_description(),
  }
end

test_data.zombie = read_type(test_data.zombie_corpse)
test_data.dog = read_type(test_data.dog_corpse)
test_data.feral = read_type(test_data.feral_corpse)
test_data.skeleton = read_type(test_data.skeleton_corpse)
test_data.acidic = read_type(test_data.acidic_corpse)
test_data.cyborg = read_type(test_data.cyborg_corpse)
test_data.rock_is_null = test_data.rock:get_mtype():is_null()
