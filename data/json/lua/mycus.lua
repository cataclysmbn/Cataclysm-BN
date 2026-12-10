-- Mycus and Marloss mechanics: use actions of the Marloss berry, seed and gel and of
-- the mycus fruit, examine actions of fungal plants, harvest of fungal and Marloss
-- seeds, active Mycus mutations and the fungal infection effects.
-- data/json/preload.lua registers the callbacks; item JSON resolves use actions
-- before main.lua runs.
-- The use actions keep their names (MARLOSS, MARLOSS_SEED, MARLOSS_GEL, MYCUS): the
-- mutagen code recognizes these names as safe for the Mycus.

local mycus = {}

local trait_marloss = MutationBranchId.new("MARLOSS")
local trait_marloss_blue = MutationBranchId.new("MARLOSS_BLUE")
local trait_marloss_yellow = MutationBranchId.new("MARLOSS_YELLOW")
local trait_marloss_avoid = MutationBranchId.new("MARLOSS_AVOID")
local trait_thresh_marloss = MutationBranchId.new("THRESH_MARLOSS")
local trait_thresh_mycus = MutationBranchId.new("THRESH_MYCUS")
local trait_prof_feral = MutationBranchId.new("PROF_FERAL")
local trait_m_dependent = MutationBranchId.new("M_DEPENDENT")
local morale_marloss = MoraleTypeDataId.new("morale_marloss")
local effect_fungus = EffectTypeId.new("fungus")
local effect_spores = EffectTypeId.new("spores")
local mon_spore = MonsterTypeId.new("mon_spore")
local ter_marloss = TerId.new("t_marloss")
local category_mycus = MutationCategoryTraitId.new("MYCUS")
local trait_m_immune = MutationBranchId.new("M_IMMUNE")
local trait_m_defender = MutationBranchId.new("M_DEFENDER")
local trait_m_spores = MutationBranchId.new("M_SPORES")
local trait_m_fertile = MutationBranchId.new("M_FERTILE")
local effect_teleglow = EffectTypeId.new("teleglow")
local effect_nausea = EffectTypeId.new("nausea")
local mon_fungal_blossom = MonsterTypeId.new("mon_fungal_blossom")
local ter_fungus = TerId.new("t_fungus")
local ter_shrub_fungal = TerId.new("t_shrub_fungal")
local ter_tree_fungal = TerId.new("t_tree_fungal")
local ter_marloss_tree = TerId.new("t_marloss_tree")
local furn_null = FurnId.new("f_null")
local furn_flower_marloss = FurnId.new("f_flower_marloss")
local furn_flower_fungal = FurnId.new("f_flower_fungal")
local itype_marloss_berry = ItypeId.new("marloss_berry")
local itype_marloss_seed = ItypeId.new("marloss_seed")
local itype_mycus_fruit = ItypeId.new("mycus_fruit")
local itype_nectar = ItypeId.new("nectar")
local itype_withered = ItypeId.new("withered")
local bp_torso = BodyPartTypeId.new("torso"):int_id()

---@class MarlossColor
---@field trait MutationBranchId
---@field addiction AddictionType

-- Same order as the old C++ table, so the addiction changes happen in the same order.
---@type MarlossColor[]
local colors = {
  { trait = trait_marloss_blue, addiction = AddictionType.MARLOSS_B },
  { trait = trait_marloss_yellow, addiction = AddictionType.MARLOSS_Y },
  { trait = trait_marloss, addiction = AddictionType.MARLOSS_R },
}

-- Legacy nutrition: mod_stored_nutr( 10 ) took round( 10 * 2500 / 288 ) kcal.
local kcal_of_10_nutrition = 87
-- thirst_levels::very_thirsty in src/character.h.
local thirst_very_thirsty = 240

---@param who Character
---@param bonus integer
---@param max_bonus integer
local function add_marloss_morale(who, bonus, max_bonus)
  who:add_morale(
    morale_marloss,
    bonus,
    max_bonus,
    TimeDuration.from_hours(1),
    TimeDuration.from_minutes(30),
    false,
    nil
  )
end

---@param it Item
---@return string
local function item_name(it) return it:tname(1, true, 0) end

---Mutation drain after a strange meal: random mutation, pain, hunger, thirst and fatigue.
---@param who Character
local function mutate_and_drain(who)
  who:mutate()
  who:mod_pain(2 * gapi.rng(1, 5))
  who:mod_stored_kcal(-kcal_of_10_nutrition)
  who:mod_thirst(10)
  who:mod_fatigue(5)
end

---Removes the three Marloss colors and their addictions.
---@param who Character
local function purge_colors(who)
  for _, color in ipairs(colors) do
    who:unset_mutation(color.trait)
    who:rem_addiction(color.addiction)
  end
end

---Marlossifies the ground near the eater and wakes friendly spores.
---@param who Character
local function spawn_spores(who)
  local here = gapi.get_map()
  local center = who:bub_pos()
  local spores_spawned = 0
  for _, dest in ipairs(here:closest_points_first(center, 4)) do
    if here:passable(dest) then
      local dist = dest:rl_dist(center)
      if gapi.x_in_y(1, dist) then here:marlossify(dest) end
      if gapi.get_creature_at(dest) == nil and gapi.one_in(10 + 5 * dist) and gapi.one_in(spores_spawned * 2) then
        local spore = gapi.place_monster_at(mon_spore, dest)
        if spore ~= nil then
          spore.friendly = -1
          spores_spawned = spores_spawned + 1
        end
      end
    end
  end
end

---@param who Character
---@return boolean
local function marloss_prevented(who)
  if who:is_npc() then return true end
  if who:has_trait(trait_marloss_avoid) then
    gapi.add_msg(
      MsgType.warning,
      --~ "Uh-uh" is a sound used for "nope", "no", etc.
      locale.gettext("After what happened that last time?  uh-uh.  You're not eating that alien poison.")
    )
    return true
  end
  if who:has_trait(trait_thresh_mycus) then
    gapi.add_msg(MsgType.info, locale.gettext("We no longer require this scaffolding.  We reserve it for other uses."))
    return true
  end
  return false
end

---Eating Marloss of `current_color` (a MarlossColor.trait).
---@param who Character
---@param it Item
---@param pos TripointBubMs
---@param current_color MutationBranchId
local function marloss_common(who, it, pos, current_color)
  if who:has_trait(current_color) or who:has_trait(trait_thresh_marloss) then
    gapi.add_msg(
      MsgType.good,
      string.format(
        locale.gettext(
          "As you eat the %s, you have a near-religious experience, feeling at one with your surroundings…"
        ),
        item_name(it)
      )
    )
    add_marloss_morale(who, 100, 1000)
    for _, color in ipairs(colors) do
      if color.trait:str() ~= current_color:str() then who:add_addiction(color.addiction, 50) end
    end
    who:set_stored_kcal(who:max_stored_kcal())
    spawn_spores(who)
    return
  end

  local marloss_count = 0
  for _, color in ipairs(colors) do
    if who:has_trait(color.trait) then marloss_count = marloss_count + 1 end
  end

  -- Not yet a carrier of this color: 1-3 mutate, 4-5 purify, 6 purify and clear
  -- radiation, 7 satiate, 8 vomit, 9-12 Marloss carrier, gateway or rejection.
  local effect = gapi.rng(1, 12)
  if effect <= 3 then
    gapi.add_msg(locale.gettext("It tastes extremely strange!"))
    mutate_and_drain(who)
  elseif effect <= 6 then
    gapi.add_msg(MsgType.good, locale.gettext("You feel better all over."))
    who:mod_painkiller(30)
    -- The mutagen checks see this Marloss item, which they accept as safe.
    gapi.call_iuse("PURIFIER", { user = who, item = it, pos = pos })
    if effect == 6 then who:set_rad(0) end
  elseif effect == 7 then
    gapi.add_msg(MsgType.good, locale.gettext("It is delicious, and very filling!"))
    who:set_stored_kcal(who:max_stored_kcal())
  elseif effect == 8 then
    gapi.add_msg(MsgType.bad, locale.gettext("You take one bite, and immediately vomit!"))
    who:vomit()
  elseif who:crossed_threshold() or who:has_trait(trait_prof_feral) then
    -- Mycus rejection: goo already present fights off the fungus.
    gapi.add_msg(
      MsgType.bad,
      locale.gettext(
        "You feel a familiar warmth, but suddenly it surges into an excruciating burn as you convulse, vomiting, and black out…"
      )
    )
    if who:is_avatar() then
      gapi.add_memorial_entry(
        locale.pgettext("memorial_male", "Suffered Marloss Rejection."),
        locale.pgettext("memorial_female", "Suffered Marloss Rejection.")
      )
    end
    who:vomit()
    who:mod_pain(90)
    who:hurtall(gapi.rng(40, 65), nil, true)
    who:fall_asleep(TimeDuration.from_minutes(600 - who:get_int()))
    purge_colors(who)
    who:set_mutation(trait_marloss_avoid)
  elseif marloss_count >= 2 then
    gapi.add_msg(
      MsgType.bad,
      locale.gettext(
        "You feel a familiar warmth, but suddenly it surges into painful burning as you convulse and collapse to the ground…"
      )
    )
    who:fall_asleep(TimeDuration.from_seconds(2400 - 30 * who:get_int()))
    purge_colors(who)
    who:set_mutation(trait_thresh_marloss)
    gapi.get_map():set_ter_at(who:bub_pos(), ter_marloss:int_id())
    gapi.send_event("crosses_marloss_threshold", who)
    gapi.add_msg(
      MsgType.good,
      locale.gettext(
        "You wake up in a marloss bush.  Almost *cradled* in it, actually, as though it grew there for you."
      )
    )
    gapi.add_msg(
      MsgType.good,
      --~ Beginning to hear the Mycus while conscious: that's it speaking
      locale.gettext("unity.  together we have reached the door.  we provide the final key.  now to pass through…")
    )
  else
    gapi.add_msg(locale.gettext("You feel a strange warmth spreading throughout your body…"))
    who:set_mutation(current_color)
    -- Addicted to the two other colors; the current color's craving is cured.
    for _, color in ipairs(colors) do
      if color.trait:str() == current_color:str() then
        who:rem_addiction(color.addiction)
      else
        who:add_addiction(color.addiction, 60)
      end
    end
  end
end

---@param current_color MutationBranchId
---@param ask_first boolean
---@return fun(params: ItemUseParams): integer
local function marloss_use(current_color, ask_first)
  ---@param params ItemUseParams
  return function(params)
    local who = params.user
    local it = params.item
    if
      ask_first
      and not gapi.query_yn(
        string.format(
          locale.gettext("Sure you want to eat the %s?  You could plant it in a mound of dirt."),
          it:color_in_inventory_tag() .. item_name(it) .. "</color>"
        )
      )
    then
      return 0
    end
    if marloss_prevented(who) then return 0 end
    gapi.send_event("consumes_marloss_item", { character = who, itype = it:get_type():str() })
    marloss_common(who, it, params.pos, current_color)
    return it:get_type():obj():charges_to_use()
  end
end

---Welcome our guide.  Welcome.  To. The Mycus.
---@param who Character
---@param it Item
---@param pos TripointBubMs
local function ascend(who, it, pos)
  gapi.send_event("crosses_mycus_threshold", who)
  gapi.add_msg(MsgType.neutral, locale.gettext("It tastes amazing, and you finish it quickly."))
  gapi.add_msg(MsgType.good, locale.gettext("You feel better all over."))
  who:mod_painkiller(30)
  -- Clears out some of the goo floating around.
  gapi.call_iuse("PURIFIER", { user = who, item = it, pos = pos })
  who:set_rad(0)
  -- Can't make you a whole new person, but not for lack of trying.
  who:healall(4)
  gapi.add_msg(
    MsgType.good,
    locale.gettext("As it settles in, you feel ecstasy radiating through every part of your body…")
  )
  -- Last time you'll ever have it this good.  So enjoy.
  add_marloss_morale(who, 1000, 1000)
  gapi.add_msg(
    MsgType.good,
    locale.gettext("Your eyes roll back in your head.  Everything dissolves into a blissful haze…")
  )
  who:fall_asleep(TimeDuration.from_minutes(300 - who:get_int()))
  who:unset_mutation(trait_thresh_marloss)
  who:set_mutation(trait_thresh_mycus)
  who:remove_effect(effect_fungus)
  who:remove_effect(effect_spores)

  -- Each scene shows a message in the log, then a popup in the voice of the Mycus.
  gapi.invalidate_main_ui()
  --~ The Mycus does not use the term (or encourage the concept of) "you".  The PC is a local/native organism, but is now the Mycus.
  --~ It still understands the concept, but uninitelligent fungaloids and mind-bent symbiotes should not need it.
  --~ We are the Mycus.
  gapi.popup(locale.gettext("We welcome into us.  We have endured long in this forbidding world."))
  gapi.add_msg(" ")
  gapi.add_msg(
    MsgType.good,
    locale.gettext("A sea of white caps, waving gently.  A haze of spores wafting silently over a forest.")
  )
  gapi.invalidate_main_ui()
  gapi.popup(locale.gettext('The natives have a saying: "E Pluribus Unum."  Out of many, one.'))
  gapi.add_msg(" ")
  gapi.add_msg(
    MsgType.good,
    locale.gettext(
      "The blazing pink redness of the berry.  The juices spreading across your tongue, the warmth draping over us like a lover's embrace."
    )
  )
  gapi.invalidate_main_ui()
  gapi.popup(
    locale.gettext(
      "We welcome the union of our lines in our local guide.  We will prosper, and unite this world.  Even now, our fruits adapt to better serve local physiology."
    )
  )
  gapi.add_msg(" ")
  gapi.add_msg(
    MsgType.good,
    locale.gettext(
      "The sky-blue of the seed.  The nutty, creamy flavors intermingling with the berry, a memory that will never leave us."
    )
  )
  gapi.invalidate_main_ui()
  gapi.popup(locale.gettext("As, in time, shall we adapt to better welcome those who have not received us."))
  gapi.add_msg(" ")
  gapi.add_msg(
    MsgType.good,
    locale.gettext(
      'The amber-yellow of the sap.  Feel it flowing through our veins, taking the place of the strange, thin red gruel called "blood."'
    )
  )
  gapi.invalidate_main_ui()
  gapi.popup(locale.gettext("We are the Mycus."))

  local here = gapi.get_map()
  for _, nearby in ipairs(here:points_in_radius(who:bub_pos(), 3)) do
    here:marlossify(nearby)
  end
  for _, color in ipairs(colors) do
    who:rem_addiction(color.addiction)
  end
end

---@param params ItemUseParams
---@return integer
function mycus.use_mycus(params)
  local who = params.user
  local it = params.item
  local charges = it:get_type():obj():charges_to_use()
  if who:is_npc() then return charges end

  if who:has_trait(trait_thresh_marloss) then
    ascend(who, it, params.pos)
  elseif who:has_trait(trait_thresh_mycus) and not who:has_trait(trait_m_dependent) then
    if not gapi.one_in(3) then
      who:mutate_category(category_mycus)
      who:mod_stored_kcal(-kcal_of_10_nutrition)
      who:mod_thirst(10)
      who:mod_fatigue(5)
      -- Still covers up the mutation pain.
      add_marloss_morale(who, 25, 200)
    end
  elseif who:has_trait(trait_thresh_mycus) then
    who:mod_painkiller(5)
    who:mod_stim(5)
  else
    -- Marloss is how the Mycus co-opts humans.  The fruit is for its symbiotes, so an
    -- unadapted eater gets no food from it, only sickness.
    gapi.add_msg(locale.gettext("This tastes really weird!  You're not sure it's good for you…"))
    mutate_and_drain(who)
    who:vomit()
    who:mod_healthy_mod(-8, -50)
  end
  return charges
end

mycus.use_marloss = marloss_use(trait_marloss, false)
mycus.use_marloss_seed = marloss_use(trait_marloss_blue, true)
mycus.use_marloss_gel = marloss_use(trait_marloss_yellow, false)

-- Examine and harvest actions of fungal plants.

---A fungal flower crumbles into spores when touched.
---@param who Character
---@param pos TripointBubMs
local function crumble_into_spores(who, pos)
  local here = gapi.get_map()
  gapi.add_msg(string.format(locale.gettext("The %s crumbles into spores!"), here:furn_name_at(pos)))
  here:create_spores(pos, who)
  here:set_furn_at(pos, furn_null:int_id())
  who:mod_moves(-50)
end

---@param params ExamineParams
function mycus.examine_fungus(params) crumble_into_spores(params.user, params.pos) end

---A Marloss flower gives Marloss seeds; nectar drinkers taste that it is wrong for them.
---@param params ExamineParams
function mycus.examine_flower_marloss(params)
  local who = params.user
  local pos = params.pos
  local here = gapi.get_map()
  if gapi.current_turn():season_of_year() == Season.winter then
    gapi.add_msg(MsgType.info, locale.gettext("This flower is still alive, despite the harsh conditions…"))
  end
  local nectar = gapi.create_item(itype_nectar, 1)
  if gapi.can_drink_nectar(who, nectar) then
    if
      not gapi.query_yn(
        string.format(locale.gettext("You feel out of place as you explore the %s. Drink?"), here:furn_name_at(pos))
      )
    then
      return
    end
    -- Takes 30 seconds.
    who:mod_moves(-3000)
    gapi.add_msg(MsgType.bad, locale.gettext("This flower tastes very wrong…"))
    -- If you can drink flowers, you're post-thresh and the Mycus does not want you.
    who:add_effect(effect_teleglow, TimeDuration.from_minutes(10), nil, nil)
  end
  if not gapi.query_yn(string.format(locale.gettext("Pick %s?"), here:furn_name_at(pos))) then
    gapi.call_builtin_examine("none", who, pos)
    return
  end
  here:set_furn_at(pos, furn_null:int_id())
  here:create_item_at(who:bub_pos(), itype_marloss_seed, 3)
  gapi.handle_harvest(who, itype_withered, false)
end

---A Marloss bush gives Marloss berries, or mycus fruit to those the Mycus accepts.
---@param params ExamineParams
function mycus.examine_shrub_marloss(params)
  local who = params.user
  local pos = params.pos
  if who:has_trait(trait_thresh_mycus) then
    gapi.pick_plant(who, pos, { item_type = itype_mycus_fruit, new_ter = ter_shrub_fungal:int_id() })
  elseif who:has_trait(trait_thresh_marloss) then
    local here = gapi.get_map()
    here:create_item_at(who:bub_pos(), itype_mycus_fruit, 1)
    here:set_ter_at(pos, ter_fungus:int_id())
    gapi.add_msg(MsgType.info, locale.gettext("The shrub offers up a fruit, then crumbles into a fungal bed."))
  else
    gapi.pick_plant(who, pos, { item_type = itype_marloss_berry, new_ter = ter_shrub_fungal:int_id() })
  end
end

---A Marloss tree gives Marloss berries, or mycus fruit to those the Mycus accepts.
---@param params ExamineParams
function mycus.examine_tree_marloss(params)
  local who = params.user
  local pos = params.pos
  local here = gapi.get_map()
  if who:has_trait(trait_thresh_mycus) then
    gapi.pick_plant(who, pos, { item_type = itype_mycus_fruit, new_ter = ter_tree_fungal:int_id() })
    if who:has_trait(trait_m_dependent) and gapi.one_in(3) then
      -- Folks have a better shot at keeping fed.
      gapi.add_msg(
        MsgType.info,
        locale.gettext("We have located a particularly vital nutrient deposit underneath this location.")
      )
      gapi.add_msg(MsgType.good, locale.gettext("Additional nourishment is available."))
      here:set_ter_at(pos, ter_marloss_tree:int_id())
    end
  elseif who:has_trait(trait_thresh_marloss) then
    here:create_item_at(who:bub_pos(), itype_mycus_fruit, 1)
    here:set_ter_at(pos, ter_tree_fungal:int_id())
    gapi.add_msg(MsgType.info, locale.gettext("The tree offers up a fruit, then shrivels into a fungal tree."))
  else
    gapi.pick_plant(who, pos, { item_type = itype_marloss_berry, new_ter = ter_tree_fungal:int_id() })
  end
end

---A grown fungal seed crumbles into spores.
---@param params { user: Character, pos: TripointBubMs, seed: Item, from_activity: boolean }
function mycus.harvest_fungal_seeds(params)
  crumble_into_spores(params.user, params.pos)
  gapi.get_map():clear_items_at(params.pos)
end

---A grown Marloss seed crumbles into spores, then the Mycus decides what grows there.
---@param params { user: Character, pos: TripointBubMs, seed: Item, from_activity: boolean }
function mycus.harvest_marloss_seed(params)
  local who = params.user
  local pos = params.pos
  local here = gapi.get_map()
  crumble_into_spores(who, pos)
  here:clear_items_at(pos)
  if who:has_trait(trait_m_dependent) and (who:get_kcal_percent() < 0.8 or who:get_thirst() > thirst_very_thirsty) then
    here:set_ter_at(pos, ter_marloss:int_id())
    gapi.add_msg(
      MsgType.info,
      locale.gettext(
        "We have altered this unit's configuration to extract and provide local nutriment.  The Mycus provides."
      )
    )
  elseif
    who:has_trait(trait_m_defender)
    or ((who:has_trait(trait_m_spores) or who:has_trait(trait_m_fertile)) and gapi.one_in(2))
  then
    gapi.place_monster_at(mon_fungal_blossom, pos)
    gapi.add_msg(MsgType.info, locale.gettext("The seed blooms forth!  We have brought true beauty to this world."))
  elseif who:has_trait(trait_thresh_mycus) or gapi.one_in(4) then
    here:set_furn_at(pos, furn_flower_marloss:int_id())
    gapi.add_msg(MsgType.info, locale.gettext("The seed blossoms rather rapidly…"))
  else
    here:set_furn_at(pos, furn_flower_fungal:int_id())
    gapi.add_msg(MsgType.info, locale.gettext("The seed blossoms into a flower-looking fungus."))
  end
end

-- Active Mycus mutations: each use spreads spores, blossoms or both, then switches off.

---@param params { user: Character, trait_id: MutationBranchId }
function mycus.activate_spores(params)
  params.user:spores()
  params.user:deactivate_mutation(params.trait_id)
end

---@param params { user: Character, trait_id: MutationBranchId }
function mycus.activate_blossoms(params)
  params.user:blossoms()
  params.user:deactivate_mutation(params.trait_id)
end

---@param params { user: Character, trait_id: MutationBranchId }
function mycus.activate_spores_and_blossoms(params)
  -- Double trouble!
  params.user:spores()
  params.user:blossoms()
  params.user:deactivate_mutation(params.trait_id)
end

-- Fungal infection effects.

---C++ converts a float sum to int by truncating toward zero.
---@param x number
---@return integer
local function trunc(x)
  if x >= 0 then return math.floor(x) end
  return math.ceil(x)
end

---Breathed-in spores may take root as a fungal infection.
---@param who Character
---@param eff Effect
local function spores_tick(who, eff)
  -- Equivalent to X in 150000 + health * 100.
  if
    not who:has_trait(trait_m_immune)
    and gapi.one_in(100)
    and gapi.x_in_y(eff:get_intensity(), 900 + who:get_healthy() * 0.6)
  then
    who:add_effect(effect_fungus, TimeDuration.from_turns(1), nil, nil)
  end
end

---A fungal infection grows worse over hours: cough and nausea, then spasms and
---vomiting, then permanent nausea away from fungal ground.
---@param who Character
---@param eff Effect
local function fungus_tick(who, eff)
  -- The Mycus can still be infected by accident until it gains immunity, but doesn't suffer from it.
  if who:has_trait(trait_thresh_mycus) then
    who:vomit()
    who:remove_effect(effect_fungus)
    who:add_msg_if_player(MsgType.bad, locale.gettext("We have mistakenly colonized a local guide!  Purging now."))
    return
  end

  local dur = eff:get_duration()
  local intense = eff:get_intensity()
  local bonus = trunc(who:get_healthy() / 10 + (who:resists_effect(eff) and 100 or 0))
  if intense == 1 then
    -- First hour symptoms.
    if gapi.one_in(960 + bonus * 6) then who:cough(true, 4) end
    if gapi.one_in(600) then who:add_msg_if_player(MsgType.warning, locale.gettext("You feel nauseous.")) end
    if gapi.once_every(TimeDuration.from_minutes(10)) then
      who:add_msg_if_player(MsgType.warning, locale.gettext("You smell and taste mushrooms."))
    end
    eff:mod_duration(TimeDuration.from_turns(1), false)
    if dur > TimeDuration.from_hours(1) then eff:mod_intensity(1, false) end
  elseif intense == 2 then
    -- Five hours of worse symptoms.
    if gapi.one_in(3600 + bonus * 18) then
      who:add_msg_if_player(MsgType.bad, locale.gettext("You spasm suddenly!"))
      who:mod_moves(-100)
      who:apply_damage(nil, bp_torso, 5, false)
    end
    if gapi.x_in_y(who:vomit_mod(), 4800 + bonus * 24) or gapi.one_in(12000 + bonus * 60) then
      who:add_msg_player_or_npc(
        MsgType.bad,
        locale.gettext("You vomit a thick, gray goop."),
        locale.gettext("<npcname> vomits a thick, gray goop.")
      )
      local awfulness = gapi.rng(0, 10)
      who:set_moves(-200)
      who:mod_stored_kcal(-10 * awfulness)
      who:mod_thirst(awfulness)
      who:apply_damage(nil, bp_torso, 1, false)
    end
    eff:mod_duration(TimeDuration.from_turns(1), false)
    if dur > TimeDuration.from_hours(6) then eff:mod_intensity(1, false) end
  elseif intense == 3 then
    -- Permanent symptoms.
    local on_fungus = gapi.get_map():has_ter_flag_at("FUNGUS", who:bub_pos())
    if not on_fungus and gapi.one_in(600 + 4 * bonus) then
      who:add_effect(effect_nausea, TimeDuration.from_minutes(5), nil, nil)
    end
  end
end

---Runs every turn for each character with an effect that has the EFFECT_LUA_ON_TICK flag.
---@param params OnCharacterEffectParams
function mycus.on_character_effect(params)
  local id = params.effect:get_id():str()
  if id == "fungus" then
    fungus_tick(params.char, params.effect)
  elseif id == "spores" then
    spores_tick(params.char, params.effect)
  end
end

return mycus
