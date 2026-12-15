require("docgen_common")

---@param typename string?
---@param membername string?
local slug_for = function(typename, membername)
  local clean_typename = string.gsub(tostring(typename), "%s", "")
  if membername == nil then
    return ("#sol::%s"):format(clean_typename)
  else
    return ("#sol::%s::%s"):format(clean_typename, membername)
  end
end

---@param tbl table<string|integer, any>
---@param key string
local table_contains = function(tbl, key)
  for k, v in pairs(tbl) do
    if tostring(k) == tostring(key) then return true end
  end
  return false
end

---@param str_ string
---@param blockquote boolean
local linkify_types = function(str_, blockquote)
  local dt = catadoc
  local types_table = dt["#types"]
  local enums_table = dt["#enums"]

  local tokens = extract_cpp_types(tostring(str_))

  local ret = ""

  for _, token in pairs(tokens) do
    local str, is_cppval = table.unpack(token)
    if is_cppval then
      str = string.gsub(str, "<", "&lt;")
      str = string.gsub(str, ">", "&gt;")
    else
      str = string.gsub(
        str,
        "[%a%d]+",
        ---@param k string
        function(k)
          if table_contains(types_table, k) or table_contains(enums_table, k) then
            local sub = ("[%s](#sol::%s)"):format(k, k)
            if blockquote then sub = "<code>" .. sub .. "</code>" end
            return sub
          end
          return k
        end
      )
    end
    ret = ret .. str
  end

  return ret
end

--- Joins markdown blocks with blank lines, skipping empty ones, so the page needs no reformatting by dprint.
---@param blocks (string|nil)[]
local join_blocks = function(blocks)
  local kept = {}
  for _, block in ipairs(blocks) do
    if block ~= "" then table.insert(kept, block) end
  end
  return table.concat(kept, "\n\n")
end

--- Formats prose the way dprint does outside code spans: runs of spaces become one space and `*word*` becomes `_word_`.
---@param line string
local fmt_prose = function(line)
  local parts = {}
  local is_code = false
  for part in string.gmatch(line .. "`", "([^`]*)`") do
    if not is_code then
      part = string.gsub(part, "%s+", " ")
      part = string.gsub(part, "%*([^%*%s][^%*]-)%*", "_%1_")
    end
    table.insert(parts, part)
    is_code = not is_code
  end
  return table.concat(parts, "`")
end

--- Quotes comment lines the way dprint formats them. A text line right after a list item continues that item,
--- a line ending in two spaces gets a `\` hard break when its paragraph goes on, `*` items become `-` items,
--- and an empty quote line separates text, lists and code fences.
---@param text string
local fmt_quote = function(text)
  local lines = {}
  local kinds = {}
  local in_fence = false
  for line in string.gmatch(text, "[^\n]+") do
    local is_fence_line = string.match(line, "^%s*```") ~= nil
    local kind = "text"
    if in_fence or is_fence_line then
      kind = "code"
    elseif string.match(line, "^[%*%-] ") then
      kind = "item"
    elseif kinds[#kinds] == "item" or kinds[#kinds] == "continuation" then
      kind = "continuation"
    end
    if is_fence_line then in_fence = not in_fence end
    table.insert(lines, line)
    table.insert(kinds, kind)
  end
  ---@param kind string
  local group = function(kind) return kind == "continuation" and "item" or kind end
  local continues = { text = "text", item = "continuation", continuation = "continuation" }
  local out = {}
  for i, line in ipairs(lines) do
    local kind = kinds[i]
    if i > 1 and group(kind) ~= group(kinds[i - 1]) then table.insert(out, ">") end
    if kind == "code" then
      table.insert(out, "> " .. line)
    else
      local body = kind == "item" and string.sub(line, 3) or line
      local content = fmt_prose(string.gsub(string.gsub(body, "^%s+", ""), "%s+$", ""))
      local prefix = ({ text = "", item = "- ", continuation = "  " })[kind]
      local hard_break = kinds[i + 1] == continues[kind] and string.match(line, "  $") ~= nil
      table.insert(out, "> " .. prefix .. content .. (hard_break and "\\" or ""))
    end
  end
  return table.concat(out, "\n")
end

---@param arg_list string[]
---@param meta string?
local fmt_arg_list = function(arg_list, meta)
  local ret = " "
  local visible_arg_list = remove_hidden_args(arg_list)
  if #visible_arg_list == 0 then return ret end

  local meta_params = get_meta_param_specs(meta)
  local state
  local param_spec
  for i, value in pairs(visible_arg_list) do
    state, param_spec = next(meta_params, state)
    if state ~= nil then
      visible_arg_list[i] = param_spec.name .. ": " .. (param_spec.type or value)
    else
      visible_arg_list[i] = value
    end
  end

  ret = ret .. table.concat(visible_arg_list, ", ")
  return ret .. " "
end

---@param typename string
---@param ctor string[]
local fmt_one_constructor =
  function(typename, ctor) return typename .. ".new(" .. linkify_types(fmt_arg_list(ctor), false) .. ")" end

---@param typename string
---@param ctors string[][]
local fmt_constructors = function(typename, ctors)
  if #ctors == 0 then return "No constructors." end
  local lines = {}
  for _, v in pairs(ctors) do
    table.insert(lines, "- " .. fmt_one_constructor(typename, v))
  end
  return table.concat(lines, "\n")
end

---@param typename string?
---@param member LuaDocVariableMember
local function fmt_one_member_var(typename, member)
  local lua_rv = linkify_types(map_cpp_type_to_lua(member.vartype, true), false)
  if member.hasval then return ("🇨 Constant --> <code>%s</code> = `%s`"):format(lua_rv, tostring(member.varval)) end
  return ("🇻 Variable --> <code>%s</code>"):format(lua_rv)
end

---@param typename string?
---@param member LuaDocFunctionMember
local function fmt_one_member_func(typename, member)
  local lines = {}
  for _, overload in pairs(member.overloads) do
    local is_method = typename ~= nil and overload.args[1] == typename
    local lua_rv = map_cpp_type_to_lua(overload.retval, true)
    local lua_args = {}

    for k, v in pairs(overload.args) do
      lua_args[k] = map_cpp_type_to_lua(v, true)
    end

    if is_method then lua_args = { table.unpack(lua_args, 2) } end

    local sigFmt = overload.retval ~= "nil" and "(%s) -> %s" or "(%s)"
    local sigStr = sigFmt:format(fmt_arg_list(lua_args, member.comment), lua_rv)
    sigStr = linkify_types(sigStr, false)

    local kind = is_method and "🇲 Method" or "🇫 Function"
    table.insert(lines, ("%s --> <code>%s</code>"):format(kind, sigStr))
  end
  return table.concat(lines, "\\\n")
end

--- Renders a LuaLS `@class`/`@field`/`@alias` doc line as readable markdown, so option table shapes show up in the reference.
---@param line string
---@return string?
local fmt_luals_metadata_line = function(line)
  local class_name = string.match(line, "^@class%s+([%w_%.]+)")
  if class_name ~= nil then return ("Fields of `%s`:  "):format(class_name) end

  local alias_name, alias_type = string.match(line, "^@alias%s+([%w_%.]+)%s+(.-)%s*$")
  if alias_name ~= nil then return ("`%s` is %s.  "):format(alias_name, alias_type) end

  local field_name, field_type, field_desc = string.match(line, "^@field%s+([%w_]+%??)%s+(%S+)%s*(.-)%s*$")
  if field_name == nil then return nil end
  local is_optional = string.sub(field_name, -1) == "?"
  if is_optional then
    field_name = string.sub(field_name, 1, -2)
    field_type = field_type .. ", optional"
  end
  local ret = ("* `%s` (%s)"):format(field_name, field_type)
  if field_desc ~= "" then ret = ret .. ": " .. field_desc end
  return ret .. "  "
end

---@param typename string?
---@param member LuaDocMember
local fmt_one_member = function(typename, member)
  local heading = ("#### %s {%s}"):format(member.name, slug_for(typename, member.name))
  local signature
  if member.type == "var" then
    ---@cast member LuaDocVariableMember
    signature = fmt_one_member_var(typename, member)
  elseif member.type == "func" then
    ---@cast member LuaDocFunctionMember
    signature = fmt_one_member_func(typename, member)
  else
    error("  Unknown member type " .. tostring(member.type))
  end

  if member.comment then
    local com = string_concat_matches(
      member.comment,
      "[^\r\n]+",
      "\n",
      ---@param m string
      function(m)
        if string.match(m, "^@param") then return nil end
        if is_luals_metadata_line(m) then
          local formatted = fmt_luals_metadata_line(m)
          if formatted == nil then return nil end
          return linkify_types(formatted, true)
        end
        return linkify_types(m, true)
      end
    )
    return join_blocks({ heading, signature, fmt_quote(com) })
  end

  return join_blocks({ heading, signature })
end

---@param typename string?
---@param members LuaDocMember[]
local fmt_members = function(typename, members)
  if #members == 0 then
    return "No members."
  else
    local blocks = {}

    ---@param a { k: string|integer, v: LuaDocMember }
    ---@param b { k: string|integer, v: LuaDocMember }
    local ss = function(a, b) return field_sort_less(a.v, b.v) end

    local members_sorted = sort_by(wrapped(members), ss)

    -- Hide operators and serialization methods
    ---@param member LuaDocMember
    local is_hidden = function(member)
      if member.comment and member.comment:find("DEPRECATED") then return true end
      if member.name:find("^__") then return true end
      if member.name == "serialize" then return true end
      if member.name == "deserialize" then return true end
      return false
    end

    for _, it in pairs(members_sorted) do
      if not is_hidden(it.v) then table.insert(blocks, fmt_one_member(typename, it.v)) end
    end
    return join_blocks(blocks)
  end
end

---@param typename string
---@param bases string[]
local fmt_bases = function(typename, bases)
  if #bases == 0 then return "No base classes." end
  local lines = {}
  for _, v in pairs(bases) do
    table.insert(lines, "- `" .. v .. "`")
  end
  return table.concat(lines, "\n")
end

---@param typename string
---@param entries table<string, integer>
local fmt_enum_entries = function(typename, entries)
  if next(entries) == nil then
    return "No entries."
  else
    local lines = {}

    local entries_filtered = {}
    for k, v in pairs(entries) do
      -- TODO: this should not be needed
      if type(v) ~= "table" and type(v) ~= "function" then entries_filtered[k] = v end
    end

    local entries_sorted = sort_by(
      wrapped(entries_filtered),
      ---@param a { k: string|integer, v: integer }
      ---@param b { k: string|integer, v: integer }
      function(a, b) return a.v < b.v end
    )
    for _, it in pairs(entries_sorted) do
      table.insert(lines, "- `" .. tostring(it.k) .. "` = `" .. tostring(it.v) .. "`")
    end
    return table.concat(lines, "\n")
  end
end

doc_gen_func.impl = function()
  local blocks = {
    [[
# Lua API reference

> [!NOTE]
>
> This page is auto-generated from [`data/raw/generate_docs.lua`][generate_docs]
> and should not be edited directly.

> [!WARNING]
>
> In Lua, functions can be called with a `:` and pass the object itself as the first argument, eg:
>
> Members where this behaviour is intended to be used are marked as 🇲 Methods<br/>
> Their signature documentation hides the first argument to reflect that
>
> - Call 🇫 Function members with a `.`
> - Call 🇲 Method members with a `:`
>
> Alternatively, you can still call 🇲 Methods with a `.`, from the class type or the variable itself
> but a value of the given type must be passed as the first parameter (that is hidden)
>
> All of these do the same thing:
>
> - ```
>   print(Angle.from_radians(3):to_degrees())
>   ```
> - ```
>   print(Angle.to_degrees(Angle.from_radians(3)))
>   ```
> - ```
>   local a = Angle.from_radians(3)
>   print(a:to_degrees())
>   ```
> - ```
>   local a = Angle.from_radians(3)
>   print(a.to_degrees(a))
>   ```
> - ```
>   local a = Angle.from_radians(3)
>   print(Angle.to_degrees(a))
>   ```

[generate_docs]: https://github.com/cataclysmbn/Cataclysm-BN/blob/main/data/raw/generate_docs.lua]],
  }

  local dt = catadoc

  local types_table = dt["#types"]

  local types_sorted = sort_by(wrapped(types_table))
  for _, it in pairs(types_sorted) do
    local typename = tostring(it.k)
    local dt_type = it.v
    local type_comment = dt_type.type_comment
    local comment = type_comment
      and string_concat_matches(
        type_comment,
        "[^\r\n]+",
        "\n",
        ---@param m string
        function(m) return linkify_types(m, true) .. "  " end
      )

    table.insert(blocks, ("## %s {%s}"):format(typename, slug_for(typename)))
    table.insert(blocks, comment and fmt_quote(comment))
    table.insert(blocks, ("### Bases {#sol::%s::@bases}"):format(typename))
    table.insert(blocks, fmt_bases(typename, dt_type["#bases"]))
    table.insert(blocks, ("### Constructors {#sol::%s::@ctors}"):format(typename))
    table.insert(blocks, fmt_constructors(typename, dt_type["#construct"]))
    table.insert(blocks, ("### Members {#sol::%s::@members}"):format(typename))
    table.insert(blocks, fmt_members(typename, dt_type["#member"]))
  end

  table.insert(blocks, "# Enums")

  local enums_sorted = sort_by(wrapped(dt["#enums"]))
  for _, it in pairs(enums_sorted) do
    local typename = tostring(it.k)
    table.insert(blocks, ("## %s {%s}"):format(typename, slug_for(typename)))
    table.insert(blocks, "### Entries")
    table.insert(blocks, fmt_enum_entries(typename, it.v["entries"]))
  end

  table.insert(blocks, "# Libraries")

  local libs_sorted = sort_by(wrapped(dt["#libs"]))
  for _, it in pairs(libs_sorted) do
    local typename = tostring(it.k)
    local dt_lib = it.v
    table.insert(blocks, ("## %s {%s}"):format(typename, slug_for(typename)))
    table.insert(blocks, dt_lib.lib_comment)
    table.insert(blocks, "### Members")
    table.insert(blocks, fmt_members(nil, dt_lib["#member"]))
  end

  return join_blocks(blocks) .. "\n"
end
