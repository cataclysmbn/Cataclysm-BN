# Lua scripting cookbook

Here are some snippets to help you get familiar with Lua APIs and learn how to use them.
To test these examples, paste the code into the in-game Lua console by pressing the `` ` `` (backtick) key.

## Items

### Getting list of all wielded and worn items in your inventory

```lua
local you = gapi.get_avatar()
local items = you:all_items(false)

for _, item in pairs(items) do
  local status = ""
  if you:is_wielding(item) then
    status = "wielded: "
  elseif you:is_wearing(item) then
    status = "worn: "
  end
  print(status .. item:tname(1, false, 0))
end
```

<details>
<summary>Example output</summary>

```
wielded: smartphone
worn: bra
worn: panties
worn: pair of socks
worn: jeans
worn: long-sleeved shirt
worn: pair of sneakers
worn: messenger bag
worn: wrist watch
pocket knife
matchbook
clean water (plastic bottle)
clean water
```

</details>

## Monsters

### Spawning a dog near the player

```lua
local avatar = gapi.get_avatar()
local coords = avatar:get_pos_ms()
local dog_mtype = MonsterTypeId.new("mon_dog_bcollie")
local doggy = gapi.place_monster_around(dog_mtype, coords, 5)
if doggy == nil then
    gdebug.log_info("Could not spawn doggy :(")
else
    gdebug.log_info(string.format("Spawned Doggy at %s", doggy:get_pos_ms()))
end
```

## Combat

### Printing details about a combat technique when it is used

First, define the function.

```lua
on_creature_performed_technique = function(params)
  local char = params.char
  local technique = params.technique
  local target = params.target
  local damage_instance = params.damage_instance
  local move_cost = params.move_cost
  gdebug.log_info(
          string.format(
                  "%s performed %s on %s (DI: %s , MC: %s)",
                  char:get_name(),
                  technique.name,
                  target:get_name(),
                  damage_instance:total_damage(),
                  move_cost
          )
  )
end
```

Then connect the hook to the function ONLY ONCE.

```lua
game.add_hook("on_creature_performed_technique", function(...) return on_creature_performed_technique(...) end)
```

<details>
<summary>Example output</summary>

```
Ramiro Waters performed Power Hit on zombie (DI: 27.96 , MC: 58)
```

</details>

## Item Durability

### Checking and modifying item damage

```lua
local you = gapi.get_avatar()
local wielding = you:all_items(false)[1]
print(wielding:get_damage())
print(wielding:get_damage_level(4))
wielding:mod_damage(2000)
print(wielding:get_damage_level(4))
```

## Monsters

### Adding items to a monster's inventory

```lua
local target_monster = -- [[ your monster reference ]]
local scraps = gapi.create_item(ItypeId.new("scrap"), 3)
target_monster:as_monster():add_item(scraps)
```

### Randomly blocking monster interaction

Paste this into the Lua console to give monster interaction a 50% chance to
fail:

```lua
game.add_hook("on_try_monster_interaction", function(params)
    local monster = params.monster

    gapi.add_msg(string.format("you try to talk to %s", monster:get_name()))
    if math.random(2) == 1 then
        gapi.add_msg(MsgType.warning, string.format("you are too shy to interact with %s!", monster:get_name()))
        return false
    end
end)
```

Return `false` to block the normal pet, mech, or friendly-monster interaction,
or `true` to let it continue.

## NPCs

### Spawning and erasing NPCs

```lua
local player = gapi.get_avatar()
local map = gapi.get_map()
local player_pos = player:get_pos_ms()
local place_point = player_pos:xy() + Point.new(0, 2)
local new_npc = map:place_npc(place_point, "thug")

-- Later, you can erase the NPC silently
new_npc:erase()
```

### Reacting when control swaps to an NPC

Use `on_control_npc` when a mod needs to refresh state after the player takes
control of a follower NPC. The hook runs after the swap, so read the currently
controlled character with `gapi.get_avatar()`.

```lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_control_npc", function(...) return mod.on_control_npc(...) end)

mod.on_control_npc = function(params)
    local controlled = gapi.get_avatar()

    gapi.add_msg(MsgType.good, string.format("Now controlling %s.", controlled:get_name()))
end
```

## Dimensions

### Checking the current dimension

```lua
local map = gapi.get_map()

print("game dimension:", gapi.get_current_dimension_id())
print("map dimension:", map:get_bound_dimension())
print("is far-away point out of bounds:", map:is_out_of_bounds(coords.tripoint_bub_ms(500, 500, 0)))
```

### Entering and re-entering a pocket dimension

Use `world_type` and both bounds when creating a new pocket dimension. Optional
`overmap_terrain` is a z/y/x table anchored at `bounds_min_omt`. While that
dimension remains loaded in the current session, you can re-enter it with only
`dimension_id` and `target_omt`.

```lua
home_dimension = "sky_island_home"
overworld_pos = gapi.get_avatar():abs_pos()
home_omt = overworld_pos:to_omt()
local home_bounds_radius = coords.tripoint_rel_omt(2, 2, 0)

local entered = gapi.place_player_dimension_at({
  dimension_id = home_dimension,
  target_omt = home_omt,
  world_type = "pocket_dimension",
  bounds_min_omt = home_omt - home_bounds_radius,
  bounds_max_omt = home_omt + home_bounds_radius,
  boundary_terrain = "t_pd_border",
  boundary_overmap_terrain = "pd_border",
  overmap_terrain = {
    {
      { "forest", "field", "forest" },
      { "field", "field", "field" },
      { "forest", "field", "forest" },
    },
  },
})

if entered then
  gapi.add_msg("Pocket home loaded.")
end
```

### Returning to the overworld

Use the `overworld_pos` captured before entering to return to the exact map square.

```lua
gapi.place_player_dimension_at({
  dimension_id = "",
  target_ms = overworld_pos,
})
```

After returning, re-enter the loaded pocket dimension with its ID and destination.
Travel returns `false` and restores the original dimension and position if no
passable, unoccupied landing tile exists within 10 tiles of the destination.
The player does not count as an occupant when choosing a landing tile.

```lua
local reentered = gapi.place_player_dimension_at({
  dimension_id = home_dimension,
  target_omt = home_omt,
})
```

### Resetting or deleting an expedition dimension

The integration target is the
[CBN-Sky-Island expedition flow](https://github.com/graysonchao/CBN-Sky-Island/blob/main/teleport.lua),
which needs fresh expedition terrain for
[issue #9589](https://github.com/cataclysmbn/Cataclysm-BN/issues/9589).
Give the expedition a non-primary dimension ID, return to the overworld, update
mod state, and then reset its generated data:

```lua
local expedition_dimension = "sky_island_expedition"
local storage = game.mod_storage[game.current_mod]
local returned = gapi.place_player_dimension_at({
  dimension_id = "",
  target_ms = overworld_pos,
})

if returned then
  storage.is_away_from_home = false
  gapi.reset_dimension(expedition_dimension)
end
```

Both cleanup functions reject `""` because the primary overworld cannot be
removed. They also reject the current dimension and any dimension with active
load requests, such as a portal preloading its destination. Release those requests
before retrying cleanup. `reset_dimension` keeps the dimension metadata for re-entry, while
`delete_dimension` requires the full generation options on the next entry.
Cleanup makes a full save before removing dimension data, so update persistent
Lua state before calling it.

## Weather Hooks

### Reacting to weather changes

First, set up the hook in your preload.lua:

```lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_weather_changed", function(...) mod.weather_changed_alert(...) end)
game.add_hook("on_weather_updated", function(...) mod.weather_report(...) end)
```

Then define the handlers in your main.lua:

```lua
local mod = game.mod_runtime[game.current_mod]

-- Called when weather changes (e.g., clear -> rain)
mod.weather_changed_alert = function(params)
    local msg = string.format(
        "Weather changed from %s to %s!",
        params.old_weather_id,
        params.weather_id
    )
    gdebug.log_info(msg)
end

-- Called every 5 minutes with current weather data
mod.weather_report = function(params)
    local msg = string.format(
        "Current Weather: %s, Temperature: %d°C, Wind: %d km/h, Humidity: %.0f%%",
        params.weather_id,
        params.temperature,
        params.windspeed,
        params.humidity
    )
    gdebug.log_info(msg)
end
```

The ids (`weather_id`, `old_weather_id`) are strings and `temperature` and `temperature_f` are whole
degrees. Both hooks also pass `params.weather`, a `WeatherState` with the exact temperature and
the `WeatherRaw` data of the weather (see below):

```lua
mod.weather_report = function(params)
    local w = params.weather
    gdebug.log_info(string.format("%s: %.1f°C", w.type:name(), w.temperature))
end
```

### Reading the current weather at any time

`gapi.get_weather()` returns the same `WeatherState` as `params.weather` in the hooks above, but
whenever you call it, for example from an item action. The hooks only give it to you when the
weather changes or every 5 minutes. Its fields are `weather_id` (a `WeatherId`), `temperature` (°C),
`temperature_f`, `windspeed` (km/h), `winddirection`, `humidity`, `pressure` and `is_sheltered`. It
also has `type`, the `WeatherRaw` data of that weather from JSON:

```lua
local w = gapi.get_weather()

gapi.add_msg(
    string.format(
        "%s, %.1f°C, wind %d km/h, pressure %.0f%s",
        w.type:name(),
        w.temperature,
        w.windspeed,
        w.pressure,
        w.type.rains and ", rain" or ""
    )
)
```

`WeatherRaw` has these read-only fields: `id`, `ranged_penalty`, `sight_penalty`, `light_modifier`,
`sound_attn`, `dangerous`, `precip`, `rains`, `acidic` and `sun_intensity`, and the function `name()`.
The state is a snapshot: call `gapi.get_weather()` again for fresh values.

This is the weather at the player's position, including a weather override set there with
`gapi.set_omt_weather_override`. To read an override on another tile, use
`gapi.get_omt_weather_override`.

## Combat Ranged

### Reacting to shots fired and thrown items

First, set up the hooks in your preload.lua:

```lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_shoot", function(...) return mod.on_shoot_fun(...) end)
game.add_hook("on_throw", function(...) return mod.on_throw_fun(...) end)
```

Then define the handlers in your main.lua:

```lua
local mod = game.mod_runtime[game.current_mod]

mod.on_shoot_fun = function(params)
    ---@type Item
    local gun = params.gun
    ---@type Item
    local ammo_item = params.ammo
    local ammo = ItypeId.NULL_ID()
    if not ammo_item then
        ammo = gun:ammo_current()
    else
        ammo = ammo_item:get_type()
    end
    local shoot_noise = ammo:obj():slot_ammo().loudness
    gdebug.log_info(string.format("Gun sound: %d.", shoot_noise))
end

mod.on_throw_fun = function(params)
    ---@type Character
    local thrower = params.thrower
    ---@type Item
    local thrown = params.thrown
    if thrown:is_gun() then
        gdebug.log_info("Hey! Guns are not for throwing!")
    end
end
```

### Aiming, firing and reloading a gun

Call `fire_gun` to shoot without the aiming UI. Call `reload` to start the same reload activity as
the reload key.

```lua
local you = gapi.get_avatar()
local gun = you:wielded_items()[1]
if not gun or not gun:is_gun() then
    return
end

if not gun:ammo_sufficient() then
    you:reload()
    return
end

-- Show why the avatar cannot fire, like the fire key does.
if not you:can_fire_weapon(gun) then
    return
end

-- Spend 1 move per aim step and remove `aim_per_move` recoil, like the aim key does.
while you:get_moves() > 0 and you.recoil > 0 do
    local step = you:aim_per_move(gun, you.recoil)
    if step <= 0 then
        break
    end
    you:mod_moves(-1)
    you.recoil = math.max(0, you.recoil - step)
end

local p = you:get_pos_ms():raw()
local shots = you:fire_gun({ target = TripointBubMs.new(p.x + 5, p.y, p.z), shots = 3 })
gdebug.log_info(string.format("Fired %d shots.", shots))
```

## Overmap Queries

### Finding and manipulating items on the overmap

```lua
-- Find all items on the overmap at a specific location
local om_pos = OmPos.new(0, 0, 0)
local items = gapi.overmap_find_items_around(om_pos, 0)

-- Get an item from the map and keep it in Lua even if the map unloads
local map_pos = MapPos.new(100, 100, 0)
local item = gapi.get_map():find_item_at(map_pos)
if item then
    local detached = gapi.create_detached_item(item)
    -- Later, you can reattach it to a location
    local reattached = gapi.reattach_item(detached, map_pos)
end

-- Teleport items within the same map
local source_pos = MapPos.new(100, 100, 0)
local dest_pos = MapPos.new(110, 110, 0)
gapi.get_map():move_item_at(source_pos, dest_pos)
```

## Death Hooks

### Tracking when monsters die

```lua
-- In preload.lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_mon_death", function(...) return mod.on_mon_death(...) end)
```

```lua
-- In main.lua
local mod = game.mod_runtime[game.current_mod]

mod.on_mon_death = function(params)
    ---@type Creature
    local monster = params.creature
    ---@type Character|nil
    local killer = params.killer

    local killer_name = killer and killer:get_name() or "Unknown"
    gdebug.log_info(string.format("%s was killed by %s", monster:get_name(), killer_name))
end
```

### Tracking character deaths

```lua
-- In preload.lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_char_death", function(...) return mod.on_char_death(...) end)
```

```lua
-- In main.lua
local mod = game.mod_runtime[game.current_mod]

mod.on_char_death = function(params)
    ---@type Character
    local char = params.char
    ---@type Character|nil
    local killer = params.killer

    if char == gapi.get_avatar() then
        gdebug.log_info("You have died!")
    end
end
```

## Character Combat Stats

### Getting attack and stamina costs

```lua
local you = gapi.get_avatar()
local items = you:all_items(false)

for _, item in pairs(items) do
    print(
        item:tname(1, false, 0) 
        .. " { attack cost: " .. item:attack_cost() 
        .. ", stamina cost: " .. item:stamina_cost()
        .. ", melee stamina cost: " .. you:get_melee_stamina_cost(item)
        .. " }"
    )
end

-- Check for special abilities
print("Uncanny dodge: " .. (you:uncanny_dodge() and "yes" or "no"))
```

## Character Magics

### Learn a new spell and forget it

learning a spell:

```lua
local u = gapi.get_avatar()
local km = u:get_magic()
local ex_sp = SpellTypeId.new("example_template")
km:learn_spell(ex_sp, u, true) -- learn forced
print( km:knows_spell(ex_sp) ) -- check
```

forgetting a spell:

```lua
local u = gapi.get_avatar()
local km = u:get_magic()
local ex_sp = SpellTypeId.new("example_template")
km:forget_spell(ex_sp)         -- forget
print( km:knows_spell(ex_sp) ) -- check again
```

## Dynamic Item Actions

All item, bionic, and mutation callback tables are keyed by string id and take a
table of optional callback functions. Every callback receives a single `params`
table with named fields.

### game.iuse_functions

| Callbacks | params fields         |
| --------- | --------------------- |
| `use`     | `user`, `item`, `pos` |
| `can_use` | `user`, `item`, `pos` |

`use` returns an `int` (time cost in moves). `can_use` returns `bool`.

```lua
game.iuse_functions["my_custom_item"] = {
    use = function(params)
        local user = params.user
        local item = params.item
        gdebug.log_info("Using: " .. item:tname(1))
        return 0  -- Return time cost in moves
    end,

    can_use = function(params)
        -- Return true to allow use, false to prevent
        return true
    end
}
```

### Item lifecycle callbacks

Several additional callback tables let you react to item events.

### game.iwieldable_functions

| Callbacks                                | params fields               |
| ---------------------------------------- | --------------------------- |
| `on_wield`                               | `user`, `item`, `move_cost` |
| `on_unwield`, `can_wield`, `can_unwield` | `user`, `item`              |

---
### game.iwearable_functions
| Callbacks | params fields |
|-----------|---------------|
| `on_wear`, `on_takeoff`, `can_wear`, `can_takeoff` | `user`, `item` |
---

### game.iequippable_functions

| Callbacks               | params fields                              |
| ----------------------- | ------------------------------------------ |
| `on_durability_change`  | `user`, `item`, `old_damage`, `new_damage` |
| `on_repair`, `on_break` | `user`, `item`                             |

---
### game.istate_functions
| Callbacks            | params fields         |
|--------------------- | --------------------- |
| `on_tick`, `on_drop` | `user`, `item`, `pos` |
| `on_pickup`          | `user`, `item`        |
---

### game.iconsume_functions

Keyed by item id. `on_try_consume` runs before the food's edibility checks and
eat-confirmation prompt, or before medication is applied (even before the
required-tool check): return `false` to interrupt the consume, or modify the
`params` fields to override the values the game applies. Callback side effects
persist even if the checks then fail or the player declines, and the item is
left alone unless the callback changed it — so the callback can implement its
own consumption (`params.item:mod_charges( -1 )`) and return `false`.

| Callbacks               | params fields                                                               |
| ----------------------- | --------------------------------------------------------------------------- |
| `on_try_consume`        | `char`, `item`, `nutrition`, `thirst`, `fun`, `fun_max`, `skip_cannibalism` |
| `on_consume`            | `char`, `item`, `nutrition`, `thirst`, `fun`, `fun_max`                     |
| `on_get_consume_values` | `char`, `item`, `nutrition`, `thirst`, `fun`, `fun_max`, `skip_cannibalism` |

```lua
game.iconsume_functions["blood"] = {
    on_try_consume = function( params )
        gapi.add_msg( MsgType.bad, "You cannot bring yourself to drink it." )
        return false
    end
}
```

The character-wide equivalent is the `on_character_try_consume` hook: it
receives the same values in its `params` and returns a table with the override
fields (`allowed`, `nutrition`, `thirst`, `fun`, `fun_max`, `skip_cannibalism`)
instead of mutating `params`.

To change what a comestible is worth to a character, use `on_get_consume_values`
for one item or the `on_character_get_consume_values` hook for all of them. The
consume menu and item info show these values, auto eat/drink and NPCs choose
food with them, and consumption applies them. The hook runs first and returns a
table with any of `nutrition`, `thirst`, `fun`, `fun_max` and
`skip_cannibalism`, or nothing. The item callback runs second and modifies
`params`.

Both can run several times for each item, even when nothing is consumed, so they
must not change anything or show messages.

Use `on_try_consume` and `on_character_try_consume` to block or replace a
consume. They can still change the values, but those changes are not shown to
the player.

```lua
game.iconsume_functions["blood"] = {
    on_get_consume_values = function( params )
        params.nutrition = 0
        params.fun = 10
        params.fun_max = 10
        params.skip_cannibalism = true
    end
}

game.add_hook( "on_character_get_consume_values", function( params )
    if params.item:get_type():str() == "blood" then
        return { thirst = 0 }
    end
end )
```

`on_consume` is the post-consume counterpart: it runs after the item has
actually been consumed (charges deducted, effects applied), receives the
values the game applied (`char`, `item`, `nutrition`, `thirst`, `fun`,
`fun_max`), and its return value is ignored. The character-wide equivalent is
the `on_character_consume` hook with the same `params` fields.

`params.item` is still the consumed item, so `params.item.charges` can be 0
when the last charge was eaten; the game removes the item afterwards. Do not
keep a reference to it.

Food and medication both run these callbacks. That covers eating, taking
medication, and medication that an NPC accepts in dialogue. For parenteral
medication (`NO_INGEST`, such as injections) `nutrition` and `thirst` are 0.
Other consumption paths (bionic fuel, furnace feeding, the fake item of
`consume_drug` actions) do not run them.

```lua
game.iconsume_functions["blood"] = {
    on_consume = function( params )
        gdebug.log_info( params.char:get_name() .. " drank "
            .. tostring( params.nutrition ) .. " kcal of blood" )
    end
}
```

---

### game.imelee_functions

| Callbacks         | params fields                               |
| ----------------- | ------------------------------------------- |
| `on_melee_attack` | `user`, `target`, `item`                    |
| `on_hit`          | `user`, `target`, `item`, `damage_instance` |
| `on_block`        | `user`, `source`, `item`, `damage_blocked`  |
| `on_miss`         | `user`, `item`                              |

---
### game.iranged_functions
| Callbacks                             | params fields                         |
| ------------------------------------- | ------------------------------------- |
| `on_fire`                             | `user`, `item`, `target_pos`, `shots` |
| `on_reload`, `can_fire`, `can_reload` | `user`, `item`                        |
---

`can_*` callbacks return `bool` — return `false` to block the action.

```lua
game.iwieldable_functions["cursed_sword"] = {
    on_wield = function(params)
        gdebug.log_info(params.user:get_name() .. " draws " .. params.item:tname(1))
    end,
    can_unwield = function(params)
        -- Cursed sword can't be put down
        return false
    end
}
```

### Bionic callbacks

`game.bionic_functions` is keyed by bionic string id. Each callback receives
a single `params` table.

| Callback        | params fields       | When fired                  |
| --------------- | ------------------- | --------------------------- |
| `on_activate`   | `user`, `bionic`    | After bionic is activated   |
| `on_deactivate` | `user`, `bionic`    | After bionic is deactivated |
| `on_installed`  | `user`, `bionic_id` | After bionic is installed   |
| `on_removed`    | `user`, `bionic_id` | After bionic is removed     |

```lua
game.bionic_functions["bio_laser"] = {
    on_activate = function(params)
        gdebug.log_info(params.user:get_name() .. " activated bio_laser")
    end,
    on_installed = function(params)
        gdebug.log_info("Installed: " .. tostring(params.bionic_id))
    end
}
```

### Mutation callbacks

`game.mutation_functions` is keyed by trait string id.

| Callback        | params fields      | When fired                    |
| --------------- | ------------------ | ----------------------------- |
| `on_activate`   | `user`, `trait_id` | After mutation is toggled on  |
| `on_deactivate` | `user`, `trait_id` | After mutation is toggled off |
| `on_gain`       | `user`, `trait_id` | After mutation is gained      |
| `on_loss`       | `user`, `trait_id` | After mutation is lost        |

```lua
game.mutation_functions["TRAIT_QUICK"] = {
    on_gain = function(params)
        gdebug.log_info(params.user:get_name() .. " gained " .. tostring(params.trait_id))
    end,
    on_loss = function(params)
        gdebug.log_info(params.user:get_name() .. " lost " .. tostring(params.trait_id))
    end
}
```

### Construction callbacks

`game.construction_functions` is keyed by construction string id.

| Callback      | params fields                 | When fired                                      |
| ------------- | ----------------------------- | ----------------------------------------------- |
| `on_complete` | `char`, `pos`, `construction` | After construction has finished                 |
| `on_fail`     | `char`, `pos`, `construction` | After construction was refused at its last step |

`char` is the builder, which can be an NPC. In `on_complete`, the new terrain or furniture is already
in place.

`on_fail` runs when, for example, mined stairs would lead into lava. The unfinished construction is
gone and the tile may have changed, so check it if you need to know the result. It does not run when
the builder stops early, because the work can be resumed.

```lua
game.construction_functions["constr_shallow_grave"] = {
    on_complete = function(params)
        local items = gapi.get_map():get_items_at(params.pos)
        gdebug.log_info(params.char:get_name() .. " buried " .. #items .. " items")
    end
}
```

To react to every construction, use the `on_construction_complete` and `on_construction_fail` hooks,
which get the same params. They run before `on_complete` and `on_fail`.

```lua
game.add_hook("on_construction_complete", function(params)
    local group = params.construction:obj().group:obj()
    gdebug.log_info(params.char:get_name() .. " finished: " .. group:name())
end)
```

## Trigger Zones

A trigger zone is an area that runs callbacks when a character (the avatar or an NPC) enters or
leaves it. Zones are not related to the zones that the player makes for items.

Define the zone in JSON. `on_character_enter` and `on_character_exit` are optional. Each names a
function in `game.trigger_zone_functions`:

```json
{
  "type": "trigger_zone",
  "id": "mymod_vault",
  "on_character_enter": "lua:MYMOD_VAULT_ENTER"
}
```

```lua
---@param params TriggerZoneParams
game.trigger_zone_functions["MYMOD_VAULT_ENTER"] = function(params)
    if params.char:is_avatar() then gapi.add_msg("An alarm starts to ring.") end
end
```

| params field | Description                |
| ------------ | -------------------------- |
| `char`       | The avatar or an NPC       |
| `zone`       | The `TriggerZoneRaw`       |
| `pos`        | Where the character is now |

Then place the zone, either in mapgen JSON (see
[`place_trigger_zones`](../json/map/mapgen.md#place-a-trigger-zone-for-lua-with-place_trigger_zones))
or from Lua. Both are the same kind of zone and are saved with the map.

`params.zone.id` is a `TriggerZoneId`. Compare it with another `TriggerZoneId`, or use `:str()` for
the id string.

To react to every zone, use the `on_character_enter_trigger_zone` and
`on_character_exit_trigger_zone` hooks. They get the same params and run before the callbacks.

The game checks for zones after each action of a character and at the end of the turn. A fast vehicle
can pass a small zone without entering it. NPCs outside of the current dimension are not checked.

### Adding and removing zones from Lua

This needs a `trigger_zone` in JSON with the id `mymod_ambush` and
`"on_character_enter": "lua:MYMOD_AMBUSH"`.

```lua
---@param params TriggerZoneParams
game.trigger_zone_functions["MYMOD_AMBUSH"] = function(params)
    if not params.char:is_avatar() then return end
    gapi.add_msg("It's a trap!")
    gapi.remove_trigger_zone(params.zone.id, params.pos)
end

---@param pos TripointAbsMs
local function add_ambush(pos)
    gapi.add_trigger_zone({
        id = TriggerZoneId.new("mymod_ambush"),
        shape = "rect",
        pos = pos, -- north-west corner
        width = 5,
        height = 5
    })
end
```

- You can place the same zone at many places. `remove_trigger_zone` only removes the one at the
  position. Zones with the same id that touch each other are one zone.
- `add_trigger_zone` works near the player and on saved map. Open air and solid rock that nobody
  changed are not saved, so it can fail there if they are far away.
- It throws an error if a part of the map there is not generated yet, also in a function in
  `game.mapgen_functions`. Use `place_trigger_zones` in JSON mapgen or the `on_mapgen_postprocess`
  hook instead.
- In `on_mapgen_postprocess`, the next overmap tile may not be generated yet. If a zone crosses the
  edge, add the part on each tile when the hook runs for that tile.
- If a character already stands in the new zone, `on_character_enter` runs at the next check.
- Removing a zone does not run `on_character_exit`. If `on_character_enter` gave the character an
  effect, remove it yourself.

### Checking a position

`contains` works at any time, not only in a callback:

```lua
local vault = TriggerZoneId.new("mymod_vault"):obj()
if vault:contains(gapi.get_avatar():abs_pos()) then gapi.add_msg("You are in the vault.") end

for _, found in ipairs(gapi.get_trigger_zones_at(gapi.get_avatar():abs_pos())) do
    gdebug.log_info(found.id:str())
end
```

`contains` returns `nil` if the map at the position is not loaded.

## More Combat Hooks

### Reacting to dodge, block, and technique events

```lua
-- In preload.lua
local mod = game.mod_runtime[game.current_mod]
game.add_hook("on_creature_dodged", function(...) return mod.on_creature_dodged(...) end)
game.add_hook("on_creature_blocked", function(...) return mod.on_creature_blocked(...) end)
game.add_hook("on_creature_performed_technique", function(...) return mod.on_creature_performed_technique(...) end)
game.add_hook("on_creature_melee_attacked", function(...) return mod.on_creature_melee_attacked(...) end)
```

```lua
-- In main.lua
local mod = game.mod_runtime[game.current_mod]

mod.on_creature_dodged = function(params)
    ---@type Character
    local char = params.char
    ---@type Creature
    local source = params.source
    local difficulty = params.difficulty
    gdebug.log_info(string.format("%s dodged %s (DC: %d)", char:get_name(), source:get_name(), difficulty))
end

mod.on_creature_blocked = function(params)
    ---@type Character
    local char = params.char
    ---@type Creature
    local source = params.source
    local bodypart_id = params.bodypart_id
    local damage_blocked = params.damage_blocked
    gdebug.log_info(string.format(
        "%s blocked %s on %s (blocked: %.1f damage)",
        char:get_name(),
        source:get_name(),
        bodypart_id,
        damage_blocked
    ))
end

mod.on_creature_melee_attacked = function(params)
    ---@type Character
    local char = params.char
    ---@type Creature
    local target = params.target
    if params.success then
        gdebug.log_info(string.format("%s hit %s", char:get_name(), target:get_name()))
    else
        gdebug.log_info(string.format("%s missed %s", char:get_name(), target:get_name()))
    end
end
```

## Item Type Information

### Querying item type properties via ItypeId

```lua
local item_type = ItypeId.new("9mm")

-- Get the item type object (ItypeRaw)
local itype_raw = item_type:obj()

-- Access item type specific data (e.g., for ammo)
if itype_raw:slot_ammo() then
    local ammo_data = itype_raw:slot_ammo()
    print("Ammo damage: " .. ammo_data.damage)
    print("Ammo range: " .. ammo_data.range)
end

-- For containers
if itype_raw:slot_container() then
    local container_data = itype_raw:slot_container()
    print("Capacity: " .. container_data.capacity)
end

-- For tools
if itype_raw:slot_tool() then
    local tool_data = itype_raw:slot_tool()
    print("Tool quality: " .. tool_data.quality)
end
```

## Character Trap Awareness

### Checking and remembering traps

First, set a trap at a location:

```lua
local u = gapi.get_avatar()
local m = gapi.get_map()
local pos = u:get_pos_ms()
local pos4x = pos + Tripoint.new(4, 0, 0)
-- tr_landmine_buried has visibility 20. very hard to find.
local mine = TrapId.new("tr_landmine_buried"):int_id()
m:set_trap_at(pos4x, mine)
print(tostring(u:knows_trap(pos4x)))
```

Then, make the character aware of the trap:

```lua
local u = gapi.get_avatar()
local m = gapi.get_map()
local pos = u:get_pos_ms()
local pos4x = pos + Tripoint.new(4, 0, 0)
u:add_known_trap(pos4x, m:get_trap_at(pos4x))
print(tostring(u:knows_trap(pos4x)))
```

After running the second script, you can see where the trap is located instead of stepping on it.

## Time and Space

### Sun and moon, inside and outside

```lua
local u_pos = gapi.get_avatar():get_pos_ms()
local map = gapi.get_map()
local now = gapi.current_turn()

-- Found the key name from MoonPhase entries
local moon = ""
for name, num in pairs(MoonPhase) do
   if num == now:moon_phase() then
      moon = name
   end
end

print( "Are you outside?: " .. tostring(map:is_outside(u_pos)) )
print( "Are you sheltered?: " .. tostring(map:is_sheltered(u_pos)) )
print( "Today moon phase is: " .. moon )
print( "Sunset time is: " .. now:sunset():to_string_time_of_day() )
```

## Localized Weather Overrides

### Spawn a local lightning storm around the player

`gapi.set_omt_weather_override` applies a weather type to every overmap terrain tile in a radius
around a center point. The radius is measured in OMTs, so even a small value affects a noticeable
area.

```lua
local avatar = gapi.get_avatar()
local center_omt = gapi.bub_to_abs(avatar:get_pos_ms()):to_omt()

-- Radius is in OMT tiles.
gapi.set_omt_weather_override(center_omt, 2, "lightning")
```

You can also give it an expiration time:

```lua
local avatar = gapi.get_avatar()
local center_omt = gapi.bub_to_abs(avatar:get_pos_ms()):to_omt()
local expires_at = gapi.current_turn() + TimeDuration.from_minutes(30)

gapi.set_omt_weather_override(center_omt, 2, "lightning", expires_at)
```

### Check and clear a local weather override

```lua
local avatar = gapi.get_avatar()
local center_omt = gapi.bub_to_abs(avatar:get_pos_ms()):to_omt()

print("Override active: " .. tostring(gapi.has_omt_weather_override(center_omt)))
print("Current override: " .. tostring(gapi.get_omt_weather_override(center_omt)))

gapi.clear_omt_weather_override(center_omt, 2)
-- or clear everything:
-- gapi.clear_all_omt_weather_overrides()
```

Use `"thunder"` instead of `"lightning"` if you want thunderstorm weather without the stronger
lightning-storm variant.

## Terrain, Furniture and Plant Examine

Terrain and furniture can dispatch their `examine` interaction to Lua. In the
terrain or furniture JSON, set `"examine_action": "lua:NAME"` and register a
callback in `game.examine_functions`:

| Callback | params fields                         |
| -------- | ------------------------------------- |
| (single) | `user`, `pos`, `terrain`, `furniture` |

`terrain` is the `TerId` at `pos`; `furniture` is the `FurnId`, or `nil` when
the tile has no furniture. Use `:str()` for the id string and `:int_id()` for
map functions such as `set_ter_at`.

```lua
game.examine_functions["my_shrine"] = function( params )
    gdebug.log_info( params.user:get_name() .. " examines " .. params.terrain:str() )
    params.user:mod_fatigue( 5 )
end
```

```json
{
  "type": "furniture",
  "id": "f_my_shrine",
  "name": "shrine",
  "description": "An old shrine.",
  "symbol": "&",
  "color": "white",
  "move_cost_mod": 1,
  "required_str": -1,
  "examine_action": "lua:my_shrine"
}
```

### Auto-foraging

The `AUTO_FORAGING` option automatically harvests adjacent flora. Which flora
qualify is defined per terrain/furniture by the JSON field `"forage_class"`
instead of a hardcoded whitelist, so Lua-examinable flora participate too:

```json
"forage_class": "bushes"
```

Valid values are `"bushes"`, `"trees"`, and `"flowers"`, or an array to combine
them (`"forage_class": [ "bushes", "trees" ]`). Terrain is foraged for bushes
and trees, furniture for flowers. A `lua:` examine action needs an explicit
`forage_class` to be auto-foraged.

Without `forage_class`, the class follows the examine action: the built-in
harvest actions keep the classes they always had (`shrub_wildveggies` and
`shrub_marloss`: bushes; `harvest_ter` and `tree_marloss`: trees;
`harvest_ter_nectar`: bushes and trees; `harvest_furn` and
`harvest_furn_nectar`: flowers), and every other action is not foraged. An
entry that sets its own `examine_action` (also through `copy-from` or a mod
override) does not inherit `forage_class`; set it again if needed.

### Seed harvest callbacks

When a plant is harvested, the behavior is normally chosen from the seed's
`seed_data`. A seed may instead delegate its entire harvest to Lua by setting
`"harvest_action": "lua:NAME"` inside its `seed_data`; the callback in
`game.harvest_functions["NAME"]` then fully replaces the hardcoded harvest
(including the special fungal seed handling):

| Callback | params fields                          |
| -------- | -------------------------------------- |
| (single) | `user`, `pos`, `seed`, `from_activity` |

`from_activity` is true when a farm-zone activity harvests the plant (the C++
harvest tags the produce with the harvester's name in that case).

```json
{
  "type": "COMESTIBLE",
  "id": "marloss_seed",
  "name": { "str": "Marloss seed" },
  "//": "…",
  "seed_data": {
    "fruit": "null",
    "plant_name": "marloss berry",
    "grow": "14 days",
    "harvest_action": "lua:marloss_harvest"
  }
}
```

```lua
---@param params { user: Character, pos: TripointBubMs, seed: Item, from_activity: boolean }
game.harvest_functions["marloss_harvest"] = function( params )
    local map = gapi.get_map()
    map:set_ter_at( params.pos, TerId.new( "t_marloss" ):int_id() )
    -- Remove the grown plant and the planted seed item, as the C++ harvest
    -- would have.
    map:set_furn_at( params.pos, FurnId.new( "f_null" ):int_id() )
    map:i_clear( params.pos )
    -- The C++ harvest takes 10 seconds.
    params.user:mod_moves( -1000 )
end
```

The C++ harvest does not run, so the callback is responsible for the whole
harvest: it must replace the grown plant furniture (the furniture with the
`GROWTH_HARVEST` flag) and clear or transform the planted seed item, and it
should charge the time it takes. If the grown plant is still there after the
callback, the game reports an error and applies the plant's default transform
(clearing the tile's items), because farm zones would otherwise harvest the
same tile forever. That fallback is triggered by the `GROWTH_HARVEST` flag
itself, so multi-stage crops cannot skip the transform: a callback that turns
the plant into a _different_ harvestable stage has that stage immediately
replaced by the new furniture's own default transform.

## Custom Addiction Types

1. Define the type in JSON (fields in
   [Addiction types](../json/creatures/addictions.md)).
2. Set `"on_withdrawal": "lua:NAME"` on the type.
3. Put the callback in `game.addiction_functions["NAME"]`.

The callback replaces the built-in withdrawal effects while the character is in
withdrawal. Set `withdrawal_interval` to call it less often than every turn.

| params field | Description                                                  |
| ------------ | ------------------------------------------------------------ |
| `char`       | The addicted character                                       |
| `addiction`  | The addiction type id                                        |
| `intensity`  | The addiction level                                          |
| `sated`      | Turns until withdrawal starts (negative while in withdrawal) |

```json
{
  "type": "addiction_type",
  "id": "daily_medicine",
  "name": "daily medicine",
  "description": "You must take your medicine every day.",
  "sated_time": "1 day",
  "withdrawal_interval": "6 hours",
  "on_withdrawal": "lua:missed_dose"
}
```

```lua
---@param params { char: Character, addiction: string, intensity: integer, sated: integer }
game.addiction_functions["missed_dose"] = function( params )
    gapi.add_msg( MsgType.bad, params.char:get_name() .. " missed a dose of medicine." )
end
```

Pass the id string or an `AddictionType` value to `add_addiction`,
`rem_addiction`, `has_addiction`, `addiction_level` and item filters.

## Sprite Overrides

Draw a creature with another tile, for a disguise or a transformation. Only the picture changes: the
creature behaves as before.

```lua
local you = gapi.get_avatar()
you:set_sprite_override("mon_zombie_dog") -- any monster id or tile id
print(you:get_sprite_override()) -- mon_zombie_dog
you:clear_sprite_override()
```

This works for the player, NPCs and monsters, and is saved with them.

- The sprite replaces the whole picture, including clothes and weapons. It is flipped to match the
  direction the creature faces.
- A tile id without a sprite in the active tileset is ignored, so the creature looks normal.
- The overmap also shows the replacement for the player and NPCs, if the overmap tileset has the
  sprite.
- Special senses such as infrared, the minimap, the character preview and the text-only build still
  show the original creature.

## Monster Evolution

### Speeding up evolution

`gapi.set_evolution_day_offset( days )` moves monster evolution ahead of the
calendar (or behind it, with a negative value), by at most 3650 days. It is saved
with the world. The calendar, food rot, weather and growing animals do not change.
A monster that is already loaded reacts the next time the game loads it.

Set it from a game hook. A value set while your mod's scripts load is replaced by
the value of the world.

The call replaces the previous value, so add to the current one. Other mods can
change the same value.

```lua
-- Every killed brute moves evolution one day ahead.
table.insert( game.hooks.on_mon_death, function( params )
    if params.mon:get_type() == MonsterTypeId.new( "mon_zombie_brute" ) then
        gapi.set_evolution_day_offset( gapi.get_evolution_day_offset() + 1 )
    end
end )
```

The offset changes nothing when the world option "Monster evolution scaling
factor" is 0.

### Denying or redirecting an evolution

The `on_monster_try_evolve` hook runs before each upgrade step of a monster.
`params` has `monster`, `from` and `into`. Return `false` to deny the step, or a
table with `into` to pick another type.

```lua
table.insert( game.hooks.on_monster_try_evolve, function( params )
    -- Pets stay as they are.
    if params.monster.friendly ~= 0 then return false end
    -- Plain zombies always become tough zombies.
    if params.from == MonsterTypeId.new( "mon_zombie" ) then
        return { into = MonsterTypeId.new( "mon_zombie_tough" ) }
    end
end )
```

A denied upgrade stays due, so the game asks again later (for pets, every turn).
To stop the questions, call `params.monster:set_upgrades_enabled( false )` or
move the date with `params.monster:set_upgrade_time( day )`.

Monster groups can also spawn monsters that are already evolved. The hook does
not run for those, but the offset affects them.

### Reading upgrade data

```lua
local mtype = MonsterTypeId.new( "mon_zombie" ):obj()
if mtype.upgrades and not mtype.upgrade_group:is_null() then
    gdebug.log_info( "upgrades into group " .. mtype.upgrade_group:str() )
end
```

### Reading the species of a corpse

`item:get_mtype()` gives the monster type id of a corpse, and `:obj()` gives its
data. A type can have more than one species, so use `in_species` to test for one.

```lua
---@param item Item
local function is_zombie_corpse( item )
    return item:is_corpse() and item:get_mtype():obj():in_species( SpeciesTypeId.new( "ZOMBIE" ) )
end

---@param item Item
local function log_corpse_species( item )
    if not item:is_corpse() then return end
    for _, species in pairs( item:get_mtype():obj():get_species() ) do
        gdebug.log_info( species:str() )
    end
end
```

## Noises

### Making a noise on a tile

`gapi.make_sound` makes a noise in the game world. The player, monsters and NPCs can hear it and
react to it. To play only an audio file, use `gapi.play_variant_sound`.

```lua
local pos = gapi.get_avatar():get_pos_ms() + TripointRelMs.new(10, 0, 0)

gapi.make_sound({
    pos = pos,
    volume = Sound.from_decibel(60),
    category = SoundCategory.alarm,
    description = "a loud beep",
})
```

The table takes these keys:

| Key           | Type            | Required   | Meaning                                              |
| ------------- | --------------- | ---------- | ---------------------------------------------------- |
| `pos`         | `TripointBubMs` | Yes        | Tile that the noise comes from                       |
| `volume`      | `Sound`         | One of two | Loudness in decibels                                 |
| `tile_range`  | number          | One of two | Distance in tiles that the noise carries, 0 or more  |
| `category`    | `SoundCategory` | Yes        | Kind of noise                                        |
| `description` | string          | Yes        | What the player hears                                |
| `source`      | `Creature`      | No         | Creature that made the noise                         |
| `sfx_id`      | string          | No         | Sound effect to play                                 |
| `sfx_variant` | string          | No         | Variant of the sound effect, `"default"` if left out |

Set exactly one of `volume` and `tile_range`. A missing or wrong value raises an error that names the
key.

### Choosing how loud a noise is

Use `volume` when you know the loudness, and `tile_range` when you know how far the noise must carry.

`volume` is the loudness on the tile that the noise comes from. The game ignores noises
below 16 dB and limits them to 191 dB. Some reference points:

| Volume | Example            |
| ------ | ------------------ |
| 60 dB  | Conversation       |
| 110 dB | Car horn           |
| 160 dB | Unsuppressed rifle |

`tile_range` is the distance at which a monster with normal hearing still notices the noise over open
ground. With `0`, only a monster on the same tile notices it. The game converts the distance to
decibels:

```lua
-- Lures monsters from up to 30 tiles away over open ground.
gapi.make_sound({
    pos = gapi.get_avatar():get_pos_ms(),
    tile_range = 30,
    category = SoundCategory.alarm,
    description = "a wailing siren",
})
```

The conversion uses the background noise on the tile of the noise. Wind and rain drown out noises, so
the same `tile_range` gives more decibels in bad weather and fewer underground. For example,
`tile_range = 30` gives:

| Place and weather                        | Volume |
| ---------------------------------------- | ------ |
| Above ground, clear weather, no wind     | 58 dB  |
| Outdoors, clear weather, 36 km/h of wind | 80 dB  |
| Underground, any weather                 | 48 dB  |

Use `volume` for a noise that must always have the same loudness. The conversion does not look at what
is between the noise and the listener, so the real distance can differ:

- Walls, plants and snow make it shorter.
- A listener in a louder or quieter place than the noise, such as indoors, hears it from a different
  distance.
- On a diagonal it is about half as many tiles.
- Monsters with good hearing notice the noise from farther away.

### Choosing a category

Choose the category by what makes the noise, not by how loud it is:

| `SoundCategory`        | Use it for                                                        |
| ---------------------- | ----------------------------------------------------------------- |
| `background`           | Ambience without a clear source                                   |
| `weather`              | Rain, wind and thunder                                            |
| `music`                | Instruments, radios, jingles and ringtones                        |
| `movement`             | Footsteps, running engines and things that scrape or swish        |
| `speech`               | A living creature that talks, coughs or casts a spell             |
| `electronic_speech`    | A voice from a machine, such as a robot or a radio                |
| `activity`             | Everyday work, such as reloading, pouring or crafting             |
| `destructive_activity` | Work that breaks things, such as drilling, sawing or a jackhammer |
| `alarm`                | Beeps, sirens and other warning signals from devices              |
| `combat`               | Gunshots, explosions, blows and things that break                 |
| `alert`                | Screams, roars and shouts that call for attention                 |
| `order`                | Shouted commands                                                  |

The category also changes who reacts:

| Category                                                | Monsters | Message to the player                     |
| ------------------------------------------------------- | -------- | ----------------------------------------- |
| `background`, `weather`                                 | Ignore   | Rarely                                    |
| `music`, `movement`, `activity`, `destructive_activity` | React    | Rarely                                    |
| `speech`, `combat`, `alert`, `order`                    | React    | Always, except from the player's own tile |
| `electronic_speech`, `alarm`                            | React    | Always                                    |

### Making a noise come from a creature

Set `source` to the creature that made the noise. NPCs react only to noises that have a source.
Monsters ignore `movement` noises from their own faction.

```lua
local you = gapi.get_avatar()

gapi.make_sound({
    pos = you:get_pos_ms(),
    volume = Sound.from_decibel(80),
    category = SoundCategory.alert,
    description = "a loud whistle",
    source = you,
})
```

The game shows no message for `alert` here, because the noise comes from the player's own tile.

### When a noise is heard

The player usually hears the noise at once, in the same turn. Monsters and NPCs react when their turn
comes. Noises from a monster or an NPC, and noises of 120 dB or more without a source, wait in a
queue, so the player hears them only after the turn passes.

### Adding a sound effect

`sfx_id` and `sfx_variant` choose the audio to play when the player hears the noise. The sound pack
must have that sound effect.
