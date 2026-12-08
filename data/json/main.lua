local voltmeter = require("lua/iuse/voltmeter")
local sonar = require("lua/iuse/sonar")
local door_key = require("lua/iuse/door_key")
local slimepit = require("lua/mapgen/slimepit")
local artifact_analyzer = require("lua/iuse/artifact_analyzer")
local item_var_viewer = require("lua/iuse/item_var_viewer")
local lua_traits = require("lua/traits/lua_traits")
local lab = require("lua/mapgen/lab")
local cvd_machine = require("lua/cvd_machine")
local cooking = require("lua/cooking")
local spray_can = require("lua/spray_can")
local robofac = require("lua/robofac")
local nuclear_tear = require("lua/nuclear_tear")
local minirose = require("lua/minirose")
local plumbing = require("lua/plumbing")
local wool = require("lua/traits/wool_allergy")
local corrupted_file = require("lua/iuse/corrupted_file")
local ore_smelter = require("lua/iuse/ore_smelter")
local marloss_evangelists = require("lua/marloss_evangelists")

local mod = game.mod_runtime[game.current_mod]
local storage = game.mod_storage[game.current_mod]

mod.voltmeter = voltmeter
mod.door_key = door_key
mod.slimepit = slimepit
mod.lab = lab
mod.artifact_analyzer = artifact_analyzer
mod.item_var_viewer = item_var_viewer
mod.plumbing = plumbing
sonar.register(mod)
mod.lua_traits = lua_traits
lua_traits.register(mod)
mod.cooking = cooking
mod.spray_can = spray_can
mod.robofac = robofac
mod.nuclear_tear = nuclear_tear
mod.minirose = minirose
mod.cvd_machine = cvd_machine
mod.wool = wool
mod.corrupted_file = corrupted_file
mod.ore_smelter = ore_smelter
mod.marloss_evangelists = marloss_evangelists
