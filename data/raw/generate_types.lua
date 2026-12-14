require("docgen_common")

--[[
    Formats the base class list for a LuaLS class annotation.
    Input: bases: A sequence (like sol::vector) of base class name strings.
    Output: A string like ": Base1, Base2" or an empty string if no bases.
  ]]
---@param bases string[]
---@return string
local fmt_bases_luals = function(bases)
  -- Use ipairs as 'bases' should be a sequence (vector)
  if not bases or #bases == 0 then
    return ""
  else
    local mapped_bases = {}
    for _, base_name in ipairs(bases) do
      table.insert(mapped_bases, map_cpp_type_to_lua(base_name, false))
    end
    return " : " .. table.concat(mapped_bases, ", ")
  end
end

--[[
    Formats a single function signature string like "fun(param: type, ...): ret_type".
  ]]
---@param arg_list string[] List of types
---@param ret_type string return type
---@param class_name string The name of the owning class/library
---@param meta string? Member metadata
---@return string
local fmt_function_signature = function(arg_list, ret_type, class_name, meta)
  local params = {}

  local clean_arg_list = remove_hidden_args(arg_list)
  local meta_args = get_meta_param_specs(meta)
  local state = nil

  for i, arg_str in ipairs(clean_arg_list) do
    local lua_type = map_cpp_type_to_lua(arg_str, false)
    local arg_name
    if i == 1 and arg_str == class_name then
      arg_name = "self"
    else
      local param_spec
      state, param_spec = next(meta_args, state)
      if not param_spec then
        arg_name = "arg" .. i -- Generate placeholder name if needed
      else
        arg_name = string.gsub(param_spec.name, "[^%w_]", "_")
        lua_type = param_spec.type or lua_type
      end
    end
    table.insert(params, arg_name .. ": " .. lua_type)
  end

  local params_str = table.concat(params, ", ")
  local lua_ret_type = map_cpp_type_to_lua(ret_type, false)
  local ret_str = ""
  if lua_ret_type ~= "nil" then ret_str = ": " .. lua_ret_type end

  return "fun(" .. params_str .. ")" .. ret_str
end

---@type table<string, string>
local operator_metamethod_names = {
  __add = "add",
  __concat = "concat",
  __div = "div",
  __eq = "eq",
  __le = "le",
  __len = "len",
  __lt = "lt",
  __mod = "mod",
  __mul = "mul",
  __pow = "pow",
  __sub = "sub",
  __unm = "unm",
}

---@param member_name string
---@return string?
local get_operator_metamethod_name = function(member_name) return operator_metamethod_names[member_name] end

---@param member LuaDocFunctionMember
---@param class_name string
---@return string
local fmt_operator_annotations = function(member, class_name)
  local operator_name = get_operator_metamethod_name(tostring(member.name))
  if not operator_name or not member.overloads or #member.overloads == 0 then return "" end

  ---@type string[]
  local lines = {}
  ---@type table<string, boolean>
  local seen = {}

  for _, overload in ipairs(member.overloads) do
    local clean_arg_list = remove_hidden_args(overload.args)
    ---@type string[]
    local operand_types = {}

    for i, arg_str in ipairs(clean_arg_list) do
      if not (i == 1 and arg_str == class_name) then
        table.insert(operand_types, map_cpp_type_to_lua(arg_str, false))
      end
    end

    if #operand_types <= 1 then
      local operator_args = ""
      if #operand_types == 1 then operator_args = "(" .. operand_types[1] .. ")" end

      local operator_line = "---@operator "
        .. operator_name
        .. operator_args
        .. ": "
        .. map_cpp_type_to_lua(overload.retval, false)

      if not seen[operator_line] then
        seen[operator_line] = true
        table.insert(lines, operator_line)
      end
    end
  end

  if #lines == 0 then return "" end

  return table.concat(lines, "\n") .. "\n"
end

--[[
    Formats ---@field annotation for variable members.
  ]]
---@param member { name: string, vartype: string, comment?: string, hasval?: boolean, varval?: any }
---@param _is_static boolean (optional) Not directly used in LuaLS field, but might be relevant contextually
---@return string
local fmt_variable_field = function(member, _is_static)
  local ret = ""
  local member_name = tostring(member.name)
  if not string.match(member_name, "^[%a_][%w_]*$") then
    member_name = "['" .. member_name .. "']" -- Quote non-identifier names
  end
  local lua_type = map_cpp_type_to_lua(member.vartype, false)

  ret = ret .. "---@field " .. member_name .. " " .. lua_type
  if member.comment and member.comment ~= "" then
    ret = ret .. " @" .. string_concat_matches(member.comment, "([^\r\n]+)", "<br />")
  end
  if member.hasval then
    -- Avoid overly long or complex value representations
    local val_str = tostring(member.varval)
    if #val_str < 50 and not string.find(val_str, "\n") then ret = ret .. " # value: " .. val_str end
  end
  ret = ret .. "\n"
  return ret
end

--[[
    Formats ---@field annotation for function members, handling overloads.
  ]]
---@param signatures string[]
---@return string
local fmt_signature_union = function(signatures)
  if #signatures <= 1 then return signatures[1] or "function" end

  local wrapped = {}
  for _, signature in ipairs(signatures) do
    table.insert(wrapped, "(" .. signature .. ")")
  end
  return table.concat(wrapped, " | ")
end

---@param member LuaDocFunctionMember
---@param class_name string The name of the owning class/library
---@return string
local fmt_function_field = function(member, class_name)
  local operator_annotations = fmt_operator_annotations(member, class_name)
  if operator_annotations ~= "" then return operator_annotations end

  local ret = ""
  local member_name = tostring(member.name)
  if not string.match(member_name, "^[%a_][%w_]*$") then
    member_name = "['" .. member_name .. "']" -- Quote non-identifier names
  end

  ---@type string[]
  local signatures = {}
  ---@type table<string, boolean>
  local seen_signatures = {}
  ---@param signature string
  local add_signature = function(signature)
    if seen_signatures[signature] then return end
    seen_signatures[signature] = true
    table.insert(signatures, signature)
  end

  if member.overloads and #member.overloads > 0 then
    for _, overload in ipairs(member.overloads) do
      add_signature(fmt_function_signature(overload.args, overload.retval, class_name, member.comment))
    end
  else
    -- Fallback if no overload data? Maybe treat as any function?
    -- Or assume a default signature if possible? Let's assume 'any' for now if data is missing.
    -- Log a warning maybe?
    print(
      "Warning: No overload data found for function member: "
        .. class_name
        .. "."
        .. member_name
        .. ". Using 'function' type.\n"
    )
    add_signature("function")
  end

  local signature_union = fmt_signature_union(signatures)
  ret = ret .. "---@field " .. member_name .. " " .. signature_union
  if member.comment and member.comment ~= "" then
    ---@param m string
    local op = function(m)
      if string.match(m, "^@param") or is_luals_metadata_line(m) then return nil end
      return m
    end
    ret = ret .. " @" .. string_concat_matches(member.comment, "([^\r\n]+)", "<br />", op)
  end
  return ret .. "\n"
end

---@param annotations string
---@param class_name string
---@param annotation string
---@return string
local add_class_annotation = function(annotations, class_name, annotation)
  local pattern = "(---@class " .. class_name .. " : [^\n]+\n)"
  return (annotations:gsub(pattern, "%1" .. annotation .. "\n"))
end

---@param comment string?
---@return string[]
local custom_luals_annotations_from_comment = function(comment)
  local lines = {}
  if not comment or comment == "" then return lines end
  for line in string.gmatch(comment, "[^\r\n]+") do
    if is_luals_metadata_line(line) then table.insert(lines, "---" .. line) end
  end
  return lines
end

---@param dt LuaDocMetadata
---@return string
local collect_custom_luals_annotations = function(dt)
  local lines = {}
  local seen = {}

  ---@param comment string?
  local add_comment = function(comment)
    for _, line in ipairs(custom_luals_annotations_from_comment(comment)) do
      if not seen[line] then
        seen[line] = true
        table.insert(lines, line)
      end
    end
  end

  ---@param section table<string, LuaDocSection>
  local add_section = function(section)
    for _, item in ipairs(sort_by(wrapped(section))) do
      local data = item.v or {}
      add_comment(data.type_comment or data.lib_comment)
      for _, member in ipairs(data["#member"] or {}) do
        add_comment(member.comment)
      end
    end
  end

  add_section(dt["#types"] or {})
  add_section(dt["#libs"] or {})

  if #lines == 0 then return "" end
  return table.concat(lines, "\n") .. "\n\n"
end

---@class LuaCoordNamePart
---@field suffix string

---@class LuaCoordScaleSpec : LuaCoordNamePart
---@field method string
---@field map_squares integer

---@type LuaCoordNamePart[]
local coord_origins = {
  { suffix = "Rel" },
  { suffix = "Abs" },
  { suffix = "Bub" },
  { suffix = "Mnt" },
  { suffix = "Sm" },
  { suffix = "Omt" },
  { suffix = "Mmr" },
  { suffix = "Seg" },
  { suffix = "Om" },
}

---@type LuaCoordScaleSpec[]
local coord_scales = {
  { suffix = "Ms", method = "ms", map_squares = 1 },
  { suffix = "Veh", method = "veh", map_squares = 1 },
  { suffix = "Sm", method = "sm", map_squares = 12 },
  { suffix = "Omt", method = "omt", map_squares = 24 },
  { suffix = "Mmr", method = "mmr", map_squares = 96 },
  { suffix = "Seg", method = "seg", map_squares = 768 },
  { suffix = "Om", method = "om", map_squares = 4320 },
}

---@type table<string, LuaCoordNamePart>
local coord_origin_by_remainder_scale = {
  Veh = { suffix = "Mnt" },
  Sm = { suffix = "Sm" },
  Omt = { suffix = "Omt" },
  Mmr = { suffix = "Mmr" },
  Seg = { suffix = "Seg" },
  Om = { suffix = "Om" },
}

---@param kind "Point" | "Tripoint"
---@param origin LuaCoordNamePart
---@param scale LuaCoordScaleSpec
---@return string
local coord_class_name = function(kind, origin, scale) return kind .. origin.suffix .. scale.suffix end

---@param annotations string
---@param class_name string
---@return boolean
local has_coord_class = function(annotations, class_name)
  return string.find(annotations, "---@class " .. class_name .. " : ", 1, true) ~= nil
end

---@param lines string[]
---@param line string
---@param seen table<string, boolean>
local add_unique_line = function(lines, line, seen)
  if seen[line] then return end
  seen[line] = true
  table.insert(lines, line)
end

---@param source LuaCoordScaleSpec
---@param result LuaCoordScaleSpec
---@return boolean
local exact_scale_conversion = function(source, result)
  if source.map_squares > result.map_squares then return source.map_squares % result.map_squares == 0 end
  return result.map_squares % source.map_squares == 0
end

---@param source LuaCoordScaleSpec
---@param result LuaCoordScaleSpec
---@return boolean
local can_project_remain_scale = function(source, result)
  return result.map_squares > source.map_squares and result.map_squares % source.map_squares == 0
end

---@param class_name string
---@return string[]
local raw_offset_types_for = function(class_name)
  if string.match(class_name, "^Point") then return { "Point" } end
  return { "Point", "Tripoint" }
end

---@param annotations string
---@param kind "Point" | "Tripoint"
---@param origin LuaCoordNamePart
---@param scale LuaCoordScaleSpec
---@return string
local coord_specific_annotation = function(annotations, kind, origin, scale)
  local class_name = coord_class_name(kind, origin, scale)
  if not has_coord_class(annotations, class_name) then return "" end

  ---@type string[]
  local lines = {}
  ---@type table<string, boolean>
  local seen = {}

  if kind == "Tripoint" then
    local xy_type = coord_class_name("Point", origin, scale)
    if has_coord_class(annotations, xy_type) then
      add_unique_line(lines, "---@field xy fun(self: " .. class_name .. "): " .. xy_type, seen)
    end
  end

  for _, result_scale in ipairs(coord_scales) do
    local result_type = coord_class_name(kind, origin, result_scale)
    if
      result_scale.suffix ~= scale.suffix
      and exact_scale_conversion(scale, result_scale)
      and has_coord_class(annotations, result_type)
    then
      add_unique_line(
        lines,
        "---@field to_" .. result_scale.method .. " fun(self: " .. class_name .. "): " .. result_type,
        seen
      )
    end

    local remainder_origin = coord_origin_by_remainder_scale[result_scale.suffix]
    if remainder_origin and can_project_remain_scale(scale, result_scale) then
      local quotient_type = coord_class_name(kind, origin, result_scale)
      local remainder_type = coord_class_name("Point", remainder_origin, scale)
      if has_coord_class(annotations, quotient_type) and has_coord_class(annotations, remainder_type) then
        add_unique_line(
          lines,
          "---@field project_remain_"
            .. result_scale.method
            .. " fun(self: "
            .. class_name
            .. "): ("
            .. quotient_type
            .. ", "
            .. remainder_type
            .. ")",
          seen
        )
      end
    end
  end

  for _, raw_offset_type in ipairs(raw_offset_types_for(class_name)) do
    add_unique_line(lines, "---@operator add(" .. raw_offset_type .. "): " .. class_name, seen)
    add_unique_line(lines, "---@operator sub(" .. raw_offset_type .. "): " .. class_name, seen)
  end

  local relative_result_type = coord_class_name(kind, { suffix = "Rel" }, scale)
  if origin.suffix ~= "Rel" and has_coord_class(annotations, relative_result_type) then
    for _, relative_kind in ipairs(kind == "Tripoint" and { "Point", "Tripoint" } or { "Point" }) do
      local relative_type = coord_class_name(relative_kind, { suffix = "Rel" }, scale)
      if has_coord_class(annotations, relative_type) then
        add_unique_line(lines, "---@operator add(" .. relative_type .. "): " .. class_name, seen)
        add_unique_line(lines, "---@operator sub(" .. relative_type .. "): " .. class_name, seen)
      end
    end
    add_unique_line(lines, "---@operator sub(" .. class_name .. "): " .. relative_result_type, seen)
  elseif origin.suffix == "Rel" then
    add_unique_line(lines, "---@operator mul(integer): " .. class_name, seen)
    for _, other_origin in ipairs(coord_origins) do
      local other_type = coord_class_name(kind, other_origin, scale)
      if other_origin.suffix ~= "Rel" and has_coord_class(annotations, other_type) then
        add_unique_line(lines, "---@operator add(" .. other_type .. "): " .. other_type, seen)
      end
    end
  end

  for _, fine_scale in ipairs(coord_scales) do
    local remainder_origin = coord_origin_by_remainder_scale[scale.suffix]
    if
      remainder_origin
      and scale.map_squares > fine_scale.map_squares
      and scale.map_squares % fine_scale.map_squares == 0
    then
      for _, fine_kind in ipairs(kind == "Point" and { "Point", "Tripoint" } or { "Point" }) do
        local fine_type = coord_class_name(fine_kind, remainder_origin, fine_scale)
        local result_type = coord_class_name(kind == "Point" and fine_kind or kind, origin, fine_scale)
        if has_coord_class(annotations, fine_type) and has_coord_class(annotations, result_type) then
          add_unique_line(
            lines,
            "---@field project_combine fun(self: " .. class_name .. ", fine: " .. fine_type .. "): " .. result_type,
            seen
          )
        end
      end
    end
  end

  return table.concat(lines, "\n")
end

---@param annotations string
---@return string
local add_coord_specific_annotations = function(annotations)
  for _, kind in ipairs({ "Point", "Tripoint" }) do
    for _, origin in ipairs(coord_origins) do
      for _, scale in ipairs(coord_scales) do
        local annotation = coord_specific_annotation(annotations, kind, origin, scale)
        if annotation ~= "" then
          annotations = add_class_annotation(annotations, coord_class_name(kind, origin, scale), annotation)
        end
      end
    end
  end
  return annotations
end

--[[
    Formats ---@overload annotations and function stub for constructors ('new' function).
  ]]
---@param typename string Class name (C++ name, e.g., "TypeId")
---@param ctors string[][] @ List of constructor argument lists (C++ types).
--- Each inner table is a list of C++ type strings for one constructor.
--- An empty inner table {} signifies a constructor with no arguments.
--- If ctors is nil or an empty table, only the basic new() stub and @return are generated.
---@return string EmmyLua annotation string for the constructor.
local fmt_constructor_field = function(typename, ctors)
  local type = map_cpp_type_to_lua(typename, true)

  ---@type string[]
  local lines = {}

  table.insert(lines, "---@return " .. type)
  for _, cpp_arg_list in ipairs(ctors) do
    if cpp_arg_list and #cpp_arg_list > 0 then
      table.insert(lines, "---@overload " .. fmt_function_signature(cpp_arg_list, typename, typename, ""))
    end
  end
  table.insert(lines, "function " .. type .. ".new() end")

  return table.concat(lines, "\n") .. "\n"
end

---@diagnostic disable-next-line: undefined-global
-- Main function to generate the LuaLS type definition file content.
---@return string
doc_gen_func.impl = function()
  local full_ret = [[---@meta
-- Generated by generate_types.lua - DO NOT EDIT MANUALLY

---@class ExamineParams
---@field user Character
---@field pos TripointBubMs

---@class HookResult
---@field allowed boolean @whether the action is allowed (true) or blocked (false), defaults to true

---@class HookParams
---@field results table @shared table to store results from chained hook calls
---@field prev any @result of the previous hook call in the chain, nil for the first call
---@field [string] any

---@alias HookCallback fun(params: HookParams): HookResult|boolean|nil

---@class HookConfig
---@field fn HookCallback @function to call
---@field priority? integer @priority (defaults to 0, higher runs earlier)
---@field mod_id? string @mod id (defaults to current mod)

---@alias HookEntry HookCallback | HookConfig

---@class ItemUseParams
---@field user Character
---@field item Item
---@field pos TripointBubMs

---@class ItemEquipCheckParams
---@field user Character
---@field item Item

---@class ItemEquipParams : ItemEquipCheckParams
---@field move_cost integer

---@class ItemStateParams
---@field user Character
---@field item Item
---@field pos TripointBubMs

---@class ItemDurabilityChangeParams
---@field user Character
---@field item Item
---@field old_damage integer
---@field new_damage integer

---@class BionicCallbackParams
---@field user Character
---@field bionic Bionic

---@class LuaActivityOptions
---@field type ActivityTypeId @activity type to assign
---@field duration TimeDuration @activity duration
---@field on_finish? string @key in game.activity_functions to run when the activity finishes
---@field on_turn? string @key in game.activity_functions to run every turn
---@field name? string @display/debug name, also forwarded as callback params.name
---@field pos? TripointBubMs @activity target position; stored and forwarded as TripointAbsMs
---@field data? table @serializable named payload forwarded as callback params.data
---@field targets? Item[] @items the activity works on, such as the corpses for ACT_BUTCHER; read back with params.activity.targets
---@field interruptable? boolean @whether pause can cancel this activity; defaults to true

---@class LuaActivityCallbackParams
---@field user Character
---@field activity PlayerActivity
---@field name string
---@field pos? TripointAbsMs
---@field data table

---@alias LuaActivityFinishParams LuaActivityCallbackParams
---@alias LuaActivityFinishFunction fun(params: LuaActivityCallbackParams)
---@alias LuaActivityTurnFunction fun(params: LuaActivityCallbackParams)

---@class IuseFunctionTable
---@field use fun(params: ItemUseParams): integer
---@field can_use? fun(params: ItemUseParams): boolean

---@class IwieldableFunctionTable
---@field on_wield? fun(params: ItemEquipParams)
---@field on_unwield? fun(params: ItemEquipCheckParams)
---@field can_wield? fun(params: ItemEquipCheckParams): boolean
---@field can_unwield? fun(params: ItemEquipCheckParams): boolean

---@class IwearableFunctionTable
---@field on_wear? fun(params: ItemEquipParams)
---@field on_takeoff? fun(params: ItemEquipCheckParams)
---@field can_wear? fun(params: ItemEquipCheckParams): boolean
---@field can_takeoff? fun(params: ItemEquipCheckParams): boolean

---@class IequippableFunctionTable
---@field on_durability_change? fun(params: ItemDurabilityChangeParams)
---@field on_repair? fun(params: ItemDurabilityChangeParams)
---@field on_break? fun(params: ItemDurabilityChangeParams)

---@class IstateFunctionTable
---@field on_tick? fun(params: ItemStateParams)
---@field on_pickup? fun(params: ItemStateParams)
---@field on_drop? fun(params: ItemStateParams): boolean

---@class IconsumeFunctionTable
---@field on_get_consume_values? fun(params: ItemGetConsumeValuesParams) @changes the values the game shows and applies for this item; runs often, must have no side effects
---@field on_try_consume? fun(params: ItemTryConsumeParams): boolean @runs before the food's edibility checks and eat-confirmation prompt, or before medication is applied (even before the required-tool check); return false to interrupt the consume, modify params.nutrition/params.thirst/params.fun/params.fun_max to override them, set params.skip_cannibalism to true to skip the human-flesh consequence (overrides also affect the "eat anyway?" warnings); callback side effects persist even if the checks fail or the player declines
---@field on_consume? fun(params: ItemConsumeParams) @runs after the food or medication has actually been consumed (charges deducted, effects applied); params carries the values the game applied (overrides and enchantments included), the return value is ignored

---@class BionicFunctionTable
---@field on_activate? fun(params: BionicCallbackParams)
---@field on_deactivate? fun(params: BionicCallbackParams)
---@field on_installed? fun(params: BionicCallbackParams)
---@field on_removed? fun(params: BionicCallbackParams)

---@class ConstructionFunctionTable
---@field on_complete? fun(params: OnConstructionCompleteParams)

---@class TriggerZoneFunctionTable
---@field on_character_enter? fun(params: TriggerZoneParams) @runs after a character entered the zone
---@field on_character_exit? fun(params: TriggerZoneParams) @runs after a character left the zone, not when the zone is removed

---@class TriggerZoneOptions
---@field id string @must not be used by another trigger zone
---@field callback_id? string @key in game.trigger_zone_functions; defaults to id
---@field shape "rect"|"point"
---@field pos TripointAbsMs|TripointBubMs @north-west corner
---@field width? integer @rect only
---@field height? integer @rect only

---@alias MapgenFunction fun(...: any): any

---@class game
---@field active_mods string[]
---@field mod_runtime table<string, any>
---@field mod_storage table<string, any>
---@field on_every_x_hooks table
---@field iuse_functions table<string, (fun(params: ItemUseParams): integer) | IuseFunctionTable>
---@field iwieldable_functions table<string, IwieldableFunctionTable>
---@field iwearable_functions table<string, IwearableFunctionTable>
---@field iequippable_functions table<string, IequippableFunctionTable>
---@field istate_functions table<string, IstateFunctionTable>
---@field iconsume_functions table<string, IconsumeFunctionTable>
---@field imelee_functions table<string, table<string, function>>
---@field iranged_functions table<string, table<string, function>>
---@field bionic_functions table<string, BionicFunctionTable>
---@field mutation_functions table<string, table<string, function>>
---@field construction_functions table<string, ConstructionFunctionTable>
---@field trigger_zone_functions table<string, TriggerZoneFunctionTable>
---@field horde_behaviours table<string, function>
---@field monster_ai_functions table<string, function>
---@field monster_attitude_functions table<string, function>
---@field mapgen_functions table<string, MapgenFunction>
---@field examine_functions table<string, fun(params: { user: Character, pos: TripointBubMs, terrain: TerId, furniture: FurnId|nil })>
---@field harvest_functions table<string, fun(params: { user: Character, pos: TripointBubMs, seed: Item, from_activity: boolean })>
---@field dialogue_functions table<string, fun(params: DialogueFunctionsParams): string?>
---@field addiction_functions table<string, fun(params: { char: Character, addiction: string, intensity: integer, sated: integer })>
---@field activity_functions table<string, LuaActivityFinishFunction>
---@field hooks hooks
---@field current_mod string
---@field current_mod_path string
---@field cata_internal table
---@field add_hook fun(hook_name: string, entry: HookEntry) @Registers a hook.
game = {}

---@class DialogueFunctionsParams
---Runs when the player selects a dialogue response that leads to the talk topic id
---used as the key in `game.dialogue_functions`. Return a talk topic id string to
---redirect the conversation, or nil to keep the topic from the JSON definition.
---@field npc Npc @the NPC being talked to
---@field next_topic string @id of the talk topic the selected response leads to
dialogue_functions_params = {}

---@class OnPlayerTryMoveParams
---@field player Avatar
---@field from TripointBubMs
---@field to TripointBubMs
---@field movement_mode CharacterMoveMode
---@field via_ramp boolean
---@field mounted boolean
---@field mount Creature?
on_player_try_move = {}

---@class OnNPCTryMoveParams
---@field npc Npc
---@field from TripointBubMs
---@field to TripointBubMs
---@field movement_mode CharacterMoveMode
---@field via_ramp boolean
---@field mounted boolean
---@field mount Creature?
on_npc_try_move = {}

---@class OnMonsterTryMoveParams
---@field monster Monster
---@field from TripointBubMs
---@field to TripointBubMs
---@field force boolean
on_monster_try_move = {}

---@class OnCharacterTryMoveParams
---@field char Character
---@field from TripointBubMs
---@field to TripointBubMs
---@field movement_mode CharacterMoveMode
---@field via_ramp boolean
---@field mounted boolean
---@field mount Creature?
on_character_try_move = {}

--- Sets the values of a comestible for a character: the game shows them in the
--- consume menu and item info, uses them to choose food (auto eat/drink, NPCs),
--- and applies them when the item is consumed. It can run several times for each
--- item, even when nothing is consumed, so it must have no side effects and show
--- no messages. `nutrition`, `thirst`, `fun` and `fun_max` in the
--- params are the values computed from the item.
---@class OnCharacterGetConsumeValuesParams
---@field char Character @the character that would consume the item
---@field item Item @the comestible (food or medication)
---@field nutrition integer @effective calories (kcal) the character would gain
---@field thirst integer @thirst quenched by the item
---@field fun integer @effective fun (joy) value, taking traits and rot into account
---@field fun_max integer @maximum fun the joy would be capped at
on_character_get_consume_values = {}

--- Return nothing to keep the computed values. Omitted fields are kept too.
---@class OnCharacterGetConsumeValuesResult
---@field nutrition? integer @replaces the calories (kcal)
---@field thirst? integer @replaces the thirst quenched
---@field fun? integer @replaces the fun (joy) value
---@field fun_max? integer @replaces the cap on the fun value
---@field skip_cannibalism? boolean @true skips the human-flesh (cannibalism) warning and guilt
on_character_get_consume_values_result = {}

--- Values given to the `on_get_consume_values` item callback, which runs after
--- the `on_character_get_consume_values` hook. Modify a field to replace it.
---@class ItemGetConsumeValuesParams
---@field char Character @the character that would consume the item
---@field item Item @the comestible (food or medication)
---@field nutrition integer @calories (kcal) the character would gain
---@field thirst integer @thirst quenched by the item
---@field fun integer @fun (joy) value
---@field fun_max integer @maximum fun the joy would be capped at
---@field skip_cannibalism boolean @true skips the human-flesh (cannibalism) warning and guilt
item_get_consume_values_params = {}

--- Runs before the food's edibility checks and eat-confirmation prompt, or
--- before medication is applied (even before the required-tool check): hook
--- side effects persist even if the checks fail or the player declines, and
--- the hook also fires (and may veto) forced consumption.
---@class OnCharacterTryConsumeParams
---@field char Character @the character consuming the item (food or medication)
---@field item Item @the comestible being consumed
---@field nutrition integer @effective calories (kcal) the character would gain
---@field thirst integer @thirst quenched by the item
---@field fun integer @effective fun (joy) value, taking traits and rot into account
---@field fun_max integer @maximum fun the joy would be capped at
on_character_try_consume = {}

--- The hook runs before the checks and prompts described above; a returned
--- table with override values also affects the "eat anyway?" warnings. Hook
--- side effects persist even if the consume is then refused, and the hook
--- also fires for forced consumption.
---@class OnCharacterTryConsumeResult
---@field allowed? boolean @defaults to true; false interrupts the consume
---@field nutrition? integer @overrides the calories (kcal) applied by the game
---@field thirst? integer @overrides the thirst quenched by the item
---@field fun? integer @overrides the fun (joy) value applied by the game
---@field fun_max? integer @overrides the cap the fun value is capped at
---@field skip_cannibalism? boolean @true skips the human-flesh (cannibalism) consequence of the "eat anyway?" warnings and the post-consume guilt morale penalty
on_character_try_consume_result = {}

---@class ItemTryConsumeParams
---@field char Character @the character consuming the item (food or medication)
---@field item Item @the comestible being consumed
---@field nutrition integer @effective calories (kcal) the character would gain; may be modified to override the value applied by the game
---@field thirst integer @thirst quenched by the item; may be modified to override the value applied by the game
---@field fun integer @effective fun (joy) value, taking traits and rot into account; may be modified to override the value applied by the game
---@field fun_max integer @maximum fun the joy would be capped at; may be modified to override the value applied by the game
---@field skip_cannibalism boolean @set to true to skip the human-flesh (cannibalism) consequence of the "eat anyway?" warnings and the post-consume guilt morale penalty
item_try_consume_params = {}

--- Runs after the food or medication has actually been consumed (charges
--- deducted, effects applied); the return value is ignored. `item.charges`
--- can be 0 when the last charge was consumed.
---@class OnCharacterConsumeParams
---@field char Character @the character that ate or drank the item
---@field item Item @the comestible that was consumed
---@field nutrition integer @effective calories (kcal) the character gained, honoring overrides (0 for NO_INGEST medication)
---@field thirst integer @thirst quenched by the item, honoring overrides (0 for NO_INGEST medication)
---@field fun integer @fun (joy) value applied by the game, honoring overrides and enchantments
---@field fun_max integer @maximum fun the joy was capped at, honoring overrides
on_character_consume = {}

---@class ItemConsumeParams
---@field char Character @the character that ate or drank the item
---@field item Item @the comestible that was consumed
---@field nutrition integer @effective calories (kcal) the character gained, honoring overrides (0 for NO_INGEST medication)
---@field thirst integer @thirst quenched by the item, honoring overrides (0 for NO_INGEST medication)
---@field fun integer @fun (joy) value applied by the game, honoring overrides and enchantments
---@field fun_max integer @maximum fun the joy was capped at, honoring overrides
item_consume_params = {}

---@class OnCraftResultParams
---@field crafter Character
---@field craft Item?
---@field item Item
---@field recipe RecipeRaw
---@field batch_size integer
---@field hot_result boolean
---@field dehydrated_result boolean
on_craft_result = {}

---@class OnConstructionCompleteParams
---@field char Character @the builder, which can be an NPC
---@field pos TripointBubMs
---@field construction ConstructionId
on_construction_complete = {}

---@class TriggerZoneParams
---@field char Character @the avatar or an NPC
---@field zone TriggerZone
---@field pos TripointBubMs @where the character is now

---@class OnCharacterEnterTriggerZoneParams : TriggerZoneParams
on_character_enter_trigger_zone = {}

---@class OnCharacterExitTriggerZoneParams : TriggerZoneParams
on_character_exit_trigger_zone = {}

---@class OnCharacterResetStatsParams
---@field character Character
on_character_reset_stats = {}

---@class OnCharacterEffectAddedParams
---@field character Character
---@field effect Effect
on_character_effect_added = {}

---@class OnCharacterEffectParams
---@field character Character
---@field effect Effect
on_character_effect = {}

---@class OnMonEffectAddedParams
---@field mon Monster
---@field effect Effect
on_mon_effect_added = {}

---@class OnMonEffectParams
---@field mon Monster
---@field effect Effect
on_mon_effect = {}

---@class OnMonDeathParams
---@field mon Monster
---@field killer Creature?
on_mon_death = {}

---@class OnCharacterDeathParams
---@field char Character
---@field killer Creature?
on_character_death = {}

---@class OnShootParams
---@field shooter Character
---@field target_pos TripointBubMs
---@field shots integer
---@field gun Item
---@field ammo Item?
on_shoot = {}

---@class OnThrowParams
---@field thrower Character
---@field target_pos TripointBubMs
---@field throw_from_pos TripointBubMs
---@field thrown Item
on_throw = {}

---@class OnTryNPCInterationParams
---@field npc Npc
on_try_npc_interaction = {}

---@class OnNPCInterationParams
---@field npc Npc
on_npc_interaction = {}

---@class OnTryMonsterInteractionParams
---@field monster Monster
on_try_monster_interaction = {}

---@class OnDialogueStartParams
---@field npc Npc
---@field next_topic string
---@field prev string?
on_dialogue_start = {}

---@class OnDialogueOptionParams
---@field npc Npc
---@field next_topic string
---@field prev string?
on_dialogue_option = {}

---@class OnDialogueEndParams
---@field npc Npc
on_dialogue_end = {}

---@class OnCreatureDodgedParams
---@field char Character | Creature
---@field source Creature?
---@field difficulty integer
on_creature_dodged = {}

---@class OnCreatureBlockedParams
---@field char Character
---@field source Creature?
---@field bodypart_id BodyPartTypeId
---@field damage_instance DamageInstance
---@field damage_blocked number
on_creature_blocked = {}

---@class OnCreaturePerformedTechniqueParams
---@field char Character
---@field technique MartialArtsTechniqueRaw
---@field target Creature
---@field damage_instance DamageInstance
---@field move_cost integer
on_creature_performed_technique = {}

---@class OnCreatureMeleeAttackedParams
---@field char Character | Monster
---@field target Creature
---@field success boolean
on_creature_melee_attacked = {}

---@class OnMapgenPostprocessParams
---@field map MapgenConstructor
---@field omt TripointAbsOmt
---@field when TimePoint
on_mapgen_postprocess = {}

---@class OnExplodeParams
---@field pos TripointBubMs
---@field damage integer
---@field radius integer
---@field fire boolean
on_explosion_start = {}

---@class OnCreatureSpawnParams
---@field creature Creature
on_creature_spawn = {}

---@class OnMonsterSpawnParams
---@field monster Monster
on_monster_spawn = {}

---@class OnMonsterTryEvolveParams
---@field monster Monster
---@field from MonsterTypeId
---@field into MonsterTypeId @the type the game picked
on_monster_try_evolve = {}

---@class OnMonsterTryEvolveResult
---@field allowed? boolean @defaults to true; false denies the evolution for now
---@field into? MonsterTypeId @replaces the type the game picked
on_monster_try_evolve_result = {}

---@class OnNpcSpawnParams
---@field npc Npc
on_npc_spawn = {}

---@class OnCreatureLoadedParams
---@field creature Creature
on_creature_loaded = {}

---@class OnMonsterLoadedParams
---@field monster Monster
on_monster_loaded = {}

---@class OnNpcLoadedParams
---@field npc Npc
on_npc_loaded = {}

---@class EnchantmentConditionItemCharacterParams
---@field guy Character
---@field item Item
---@field condition_parameters table
enchantment_condition_character_item_params = {}

---@class EnchantmentConditionItemParams
---@field item Item
---@field condition_parameters table
enchantment_condition_item_params = {}

---@class EnchantmentConditionCharacterParams
---@field active boolean
---@field guy Character
---@field condition_parameters table
enchantment_condition_character_params = {}

---@class EnchantmentConditionGenericParams
---@field active boolean
---@field condition_parameters table
enchantment_condition_generic_params = {}

]]

  ---@diagnostic disable-next-line: undefined-global
  local dt = catadoc

  -- Process Classes and Libraries (Types and Libs)
  ---@param section_name string Display name for the section header
  ---@param section_data { k: string|integer, v: LuaDocSection }[] Data table (#types or #libs)
  ---@param is_class boolean True if processing classes (affects 'self', bases, constructors)
  ---@return string Generated Lua code snippet for this section
  local process_section = function(section_name, section_data, is_class)
    local ret = ""
    local section_sorted = sort_by(section_data)
    if #section_sorted == 0 then return "" end -- Skip empty sections

    ret = ret .. "--================---- " .. section_name .. " ----================\n\n"

    for _, item in ipairs(section_sorted) do
      local name = tostring(item.k) -- Class or Library name
      local data = item.v or {}
      local comment = data.type_comment or data.lib_comment or ""
      local bases = data["#bases"] or {}
      local ctors = data["#construct"] or {} -- Only used if is_class is true
      local members = data["#member"] or {}

      -- Class/Lib Annotation Start
      local bases_str = is_class and fmt_bases_luals(bases) or ""
      local comment_annot = string_concat_matches(
        comment,
        "([^\r\n]+)",
        "\n",
        ---@param m string
        function(m)
          if is_luals_metadata_line(m) then return nil end
          return "--- " .. m
        end
      )
      if comment_annot ~= "" then ret = ret .. comment_annot .. "\n" end
      ret = ret .. "---@class " .. name .. bases_str .. "\n"

      -- Process Members (Variables and Functions)
      ---@type { member: LuaDocMember, value: string }[]
      local formatted = {}
      for _, member in ipairs(members) do
        local member_name_str = tostring(member.name)

        -- Skip potentially problematic internal names if necessary
        -- Example: if string.match(member_name_str, "^__") then goto continue end

        if member.type == "var" then
          -- Determine if it's static based on context (this might need info from `data` if available)
          -- For now, assume instance vars for classes, static for libs unless specified otherwise
          local is_static_var = not is_class -- Simple assumption, may need refinement
          --   ret = ret .. fmt_variable_field(member, is_static_var)
          table.insert(formatted, { member = member, value = fmt_variable_field(member, is_static_var) })
        elseif member.type == "func" then
          -- Libraries expose functions statically (.), classes expose methods dynamically (:) by default in sol2
          -- Pass 'is_class' to fmt_function_field to decide if 'self' should be added.
          table.insert(formatted, { member = member, value = fmt_function_field(member, name) })
        else
          -- Fallback
          table.insert(formatted, {
            member = member,
            value = fmt_variable_field(
              { name = member_name_str, vartype = "any", comment = "Unknown member type" },
              not is_class
            ),
          })
        end
      end

      for _, item in
        ipairs(sort_by(
          formatted,
          ---@param a { member: LuaDocMember, value: string }
          ---@param b { member: LuaDocMember, value: string }
          function(a, b)
            if field_sort_less(a.member, b.member) then return true end
            if field_sort_less(b.member, a.member) then return false end
            return a.value < b.value
          end
        ))
      do
        ret = ret .. item.value
      end
      ret = ret .. name .. " = {}\n"

      if is_class then ret = ret .. fmt_constructor_field(name, ctors) end
      ret = ret .. "\n"
    end
    return ret
  end

  full_ret = full_ret .. collect_custom_luals_annotations(dt)

  -- Generate sections
  full_ret = full_ret .. process_section("Classes", wrapped(dt["#types"]), true)
  full_ret = full_ret .. process_section("Libraries", wrapped(dt["#libs"]), false)

  -- Process Enums (Remain largely unchanged, ensure sorting/formatting is robust)
  local enums_sorted = sort_by(wrapped(dt["#enums"]))
  if #enums_sorted > 0 then full_ret = full_ret .. "--=================---- Enums ----=================\n\n" end
  for _, item in ipairs(enums_sorted) do
    local enumname = item.k
    local dt_enum = item.v or {}
    local comment = dt_enum.enum_comment

    local comment_annot = string_concat_matches(
      comment,
      "([^\r\n]+)",
      "\n",
      ---@param m string
      function(m)
        if is_luals_metadata_line(m) then return nil end
        return "--- " .. m
      end
    )
    if comment_annot ~= "" then full_ret = full_ret .. comment_annot .. "\n" end

    full_ret = full_ret .. "---@enum " .. enumname .. "\n"
    full_ret = full_ret .. enumname .. " = {\n"

    ---@type { k: string, v: string | number | boolean }[]
    local entries_filtered = {}
    for k, v in pairs(dt_enum["entries"] or {}) do
      if type(v) == "string" or type(v) == "number" or type(v) == "boolean" then
        table.insert(entries_filtered, { k = k, v = v })
      end
    end

    local entries_sorted_by_v = sort_by(
      entries_filtered,
      ---@param a { k: string, v: string|number|boolean }
      ---@param b { k: string, v: string|number|boolean }
      function(a, b) return a.v < b.v end
    )

    local table_entries = {}
    for _, entry_item in ipairs(entries_sorted_by_v) do
      local key = tostring(entry_item.k)
      local value = entry_item.v
      local key_str
      local value_str

      -- Format key (quote if not a valid identifier)
      if string.match(key, "^[%a_][%w_]*$") and not tonumber(key) then -- Ensure it's not purely numeric either
        key_str = key
      else
        key_str = "['" .. string.gsub(key, "['\\]", "\\%1") .. "']" -- Escape quotes and backslashes within the key
      end

      -- Format value (quote strings)
      if type(value) == "string" then
        value_str = '"'
          .. string.gsub(
            value,
            '[%c"\\]',
            { ['"'] = '\\"', ["\\"] = "\\\\", ["\n"] = "\\n", ["\r"] = "\\r", ["\t"] = "\\t" }
          )
          .. '"' -- Basic escaping
      else
        value_str = tostring(value) -- numbers, booleans
      end

      table.insert(table_entries, "\t" .. key_str .. " = " .. value_str)
    end

    full_ret = full_ret .. table.concat(table_entries, ",\n") .. ",\n"
    full_ret = full_ret .. "}\n\n"
  end

  full_ret = full_ret:gsub(
    "%-%-%-@class (Point%u[%w]*)\n",
    ---@param name string
    function(name)
      if name == "PointCoord" then return "---@class " .. name .. "\n" end
      return "---@class " .. name .. " : PointCoord\n"
    end
  )
  full_ret = full_ret:gsub(
    "%-%-%-@class (Tripoint%u[%w]*)\n",
    ---@param name string
    function(name)
      if name == "TripointCoord" then return "---@class " .. name .. "\n" end
      return "---@class " .. name .. " : TripointCoord\n"
    end
  )
  full_ret = add_coord_specific_annotations(full_ret)

  return full_ret
end
