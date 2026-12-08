#!/usr/bin/env -S deno run --allow-read --allow-write --allow-run --allow-env
/**
 * @module
 *
 * Runs Cataclysm: Bright Nights tests as filename-tag shards.
 *
 * The runner discovers Catch2 filename tags, builds deterministic shards, starts the heaviest shards
 * first, and defaults local runs to the detected CPU count while CI can pass explicit limits.
 */

import { Command } from "@cliffy/command"
import { assertEquals, assertThrows } from "@std/assert"
import { pooledMap } from "@std/async"
import { emptyDir, ensureDir } from "@std/fs"
import { basename, join } from "@std/path"

type Mode = "auto" | "file-tags" | "tiles" | "legacy"

type Options = {
  mode: Mode
  jobs: number | "auto"
  slowShards: number
  nonSlowShards: number | "auto"
  shardGroup: ShardGroup
  dryRun: boolean
  testBin: string
  testOpts: string[]
}

type Shard = {
  name: string
  filters: string[]
  estimatedSeconds: number
  compute: "cpu" | "gpu_software"
}

/** One of `count` CI jobs that split the shards; `index` starts at 1. */
type ShardGroup = {
  index: number
  count: number
}

type CommandResult = {
  code: number
  stdout: string
  stderr: string
}

const defaultTestBin = "./out/build/linux-full/tests/cata_test-tiles"
const defaultTestOpts = [
  "--min-duration",
  "20",
  "--use-colour",
  "no",
  "--rng-seed",
  "1",
  "--error-format=github-action",
  "--gpu-backend=software",
]

const fixedShards: Shard[] = [
  {
    name: "00-vehicle-rails-basic",
    filters: ["vehicle_rail_movement_basic*"],
    estimatedSeconds: 8,
    compute: "cpu",
  },
  {
    name: "09-vehicle-rails-fork",
    filters: ["vehicle_rail_movement_fork"],
    estimatedSeconds: 5,
    compute: "cpu",
  },
  {
    name: "19-vehicle-rails-shifting",
    filters: ["vehicle_rail_movement_shifting*"],
    estimatedSeconds: 16,
    compute: "cpu",
  },
  {
    name: "20-visibility",
    filters: [
      "[#vision_test] ~[.]",
      "[#shadowcasting_test] ~[.]",
      "[#zlevel_visibility_cache_test] ~[.]",
      "[#visibility_prefetch_test] ~[.]",
    ],
    estimatedSeconds: 187,
    compute: "gpu_software",
  },
  {
    name: "21-vehicle-efficiency",
    filters: ["[#vehicle_efficiency_test] ~[.]"],
    estimatedSeconds: 12,
    compute: "cpu",
  },
  {
    name: "22-starting-items",
    filters: ["starting_items"],
    estimatedSeconds: 24,
    compute: "cpu",
  },
  {
    name: "29-vehicle-rails-other",
    filters: ["vehicle_rail_movement_derailed,vehicle_rail_movement_ramp"],
    estimatedSeconds: 18,
    compute: "cpu",
  },
  // Each Lua dimension test takes 40-200 s, so they do not share one shard with the rest of catalua_test.
  {
    name: "23-lua-dimension",
    filters: ["[#catalua_test] ~[slow] ~[.] lua_dimension*"],
    estimatedSeconds: 393,
    compute: "cpu",
  },
  {
    name: "24-lua-pocket-dimension",
    filters: ["[#catalua_test] ~[slow] ~[.] lua_pocket_dimension*"],
    estimatedSeconds: 199,
    compute: "cpu",
  },
  {
    name: "25-lua-dimension-other",
    filters: [
      `[#catalua_test] ~[slow] ~[.] "*dimension*" ~"lua_dimension*" ~"lua_pocket_dimension*"`,
    ],
    estimatedSeconds: 371,
    compute: "cpu",
  },
]

/** Seconds per file tag on a Windows CI runner. Unlisted tags take about 6 s. */
const tagWeights = new Map<string, number>([
  ["[#catalua_test]", 95],
  ["[#map_test]", 457],
  ["[#enchantment_test]", 276],
  ["[#crafting_test]", 135],
  ["[#electric_grid_test]", 122],
  ["[#digital_media_test]", 108],
  ["[#iteminfo_test]", 94],
  ["[#rot_test]", 88],
  ["[#overmap_test]", 77],
  ["[#visitable_remove_test]", 74],
  ["[#pet_system_test]", 72],
  ["[#book_scanning_test]", 72],
  ["[#simulation_test]", 69],
  ["[#cultivated_harvest_test]", 67],
  ["[#reading_test]", 65],
  ["[#vehicle_test]", 62],
  ["[#char_edible_rating_test]", 59],
  ["[#monster_test]", 57],
  ["[#speed_test]", 56],
  ["[#magic_spell_test]", 56],
  ["[#monster_attack_test]", 55],
  ["[#char_healing_test]", 55],
  ["[#vehicle_ramp_test]", 53],
  ["[#char_stamina_test]", 52],
  ["[#throwing_test]", 51],
  ["[#reload_magazine_test]", 50],
  ["[#melee_dodge_hit_test]", 50],
  ["[#consume_hook_test]", 49],
  ["[#item_tname_test]", 47],
  ["[#explosion_balance_test]", 44],
  ["[#projectile_test]", 41],
  ["[#iuse_test]", 41],
  ["[#monster_grab_balance_test]", 40],
  ["[#npc_talk_test]", 38],
  ["[#sound_mechanics_test]", 35],
  ["[#effective_dps_test]", 34],
  ["[#reload_selection_test]", 34],
  ["[#reloading_test]", 33],
  ["[#ranged_aiming_test]", 32],
  ["[#water_movement_test]", 30],
])

const slowTagWeights = new Map<string, number>([
  ["[#stomach_contents_test]", 136],
  ["[#weather_test]", 24],
])

/** Name filters that move tests out of their file tag shard into fixed shards. */
const tagExclusions = new Map<string, string>([["[#catalua_test]", ` ~"*dimension*"`]])

const specialTagPattern =
  /^\[#(vehicle_(efficiency|rails)|vision|shadowcasting|zlevel_visibility_cache|visibility_prefetch)_test\]$/

const parsePositiveInt = (name: string, value: string): number => {
  if (!/^[1-9][0-9]*$/.test(value)) {
    throw new Error(`${name} must be a positive integer: ${value}`)
  }
  return Number(value)
}

const commandOutput = async (
  command: string,
  args: string[],
  env: Record<string, string> = {},
): Promise<CommandResult> => {
  const result = await new Deno.Command(command, { args, env, stdout: "piped", stderr: "piped" })
    .output()
  const decoder = new TextDecoder()
  return {
    code: result.code,
    stdout: decoder.decode(result.stdout),
    stderr: decoder.decode(result.stderr),
  }
}

const detectCpuCount = async (): Promise<number> => {
  for (const [command, args] of [["nproc", []], ["getconf", ["_NPROCESSORS_ONLN"]]] as const) {
    try {
      const result = await commandOutput(command, [...args])
      if (result.code === 0) {
        return parsePositiveInt(command, result.stdout.trim())
      }
    } catch {
      // Try the next detector.
    }
  }
  return 4
}

const normalizedOptions = async (
  options: Options,
): Promise<Options & { jobs: number; nonSlowShards: number }> => {
  const jobs = options.jobs === "auto" ? await detectCpuCount() : options.jobs
  const nonSlowShards = options.nonSlowShards === "auto"
    ? Math.max(4, Math.min(8, Math.ceil(jobs * 0.75)))
    : options.nonSlowShards
  return { ...options, jobs, nonSlowShards }
}

const ensureFilenameTags = (testOpts: string[]): string[] =>
  testOpts.includes("--filenames-as-tags") ? testOpts : ["--filenames-as-tags", ...testOpts]

export const extractFileTags = (text: string): string[] =>
  [...text.matchAll(/\[#[^\]]+\]/g)].map((match) => match[0]).toSorted()
    .filter((tag, index, tags) => index === 0 || tag !== tags[index - 1])

const distributeWorkItems = (items: Shard[], shardCount: number): Shard[] => {
  const bins = Array.from({ length: shardCount }, (_, index) => ({
    name: `${String(index + 1).padStart(2, "0")}-cpu`,
    filters: [] as string[],
    estimatedSeconds: 0,
    compute: "cpu" as const,
  }))
  const sortedItems = items.toSorted((a, b) =>
    b.estimatedSeconds - a.estimatedSeconds || a.name.localeCompare(b.name)
  )
  for (const item of sortedItems) {
    bins.sort((a, b) => a.estimatedSeconds - b.estimatedSeconds || a.name.localeCompare(b.name))
    const bin = bins[0]
    bin.filters.push(...item.filters)
    bin.estimatedSeconds += item.estimatedSeconds
  }
  return bins.filter((bin) => bin.filters.length > 0)
}

const tagWorkItem = (tag: string, prefix: "slow" | "non-slow"): Shard => ({
  name: tag,
  filters: [
    prefix === "slow"
      ? `[slow] ~starting_items ${tag}`
      : `~[slow] ~[.] ${tag}${tagExclusions.get(tag) ?? ""}`,
  ],
  estimatedSeconds: (prefix === "slow" ? slowTagWeights : tagWeights).get(tag) ?? 6,
  compute: "cpu",
})

export const buildShardPlan = (
  allTags: string[],
  slowTags: string[],
  nonSlowShards: number,
  _slowShards: number,
): Shard[] => {
  const visibility = fixedShards.filter((shard) => shard.compute === "gpu_software")
  const cpuFixed = fixedShards.filter((shard) => shard.compute === "cpu")
  const nonSlowTags = allTags.filter((tag) => !specialTagPattern.test(tag))
  const slowItems = slowTags.length > 0 ? slowTags.map((tag) => tagWorkItem(tag, "slow")) : [{
    name: "slow",
    filters: ["[slow] ~starting_items"],
    estimatedSeconds: 30,
    compute: "cpu" as const,
  }]
  const cpuItems = [
    ...cpuFixed,
    ...nonSlowTags.map((tag) => tagWorkItem(tag, "non-slow")),
    ...slowItems,
  ]
  return [
    ...visibility,
    ...distributeWorkItems(cpuItems, nonSlowShards),
  ].toSorted((a, b) => b.estimatedSeconds - a.estimatedSeconds || a.name.localeCompare(b.name))
}

export const parseShardGroup = (value: string): ShardGroup => {
  const match = /^([1-9][0-9]*)\/([1-9][0-9]*)$/.exec(value)
  const group = match && { index: Number(match[1]), count: Number(match[2]) }
  if (!group || group.index > group.count) {
    throw new Error(`--shard-group must be i/n with 1 <= i <= n: ${value}`)
  }
  return group
}

/** Gives each shard, heaviest first, to the group with the least estimated time. */
export const selectShardGroup = (shards: Shard[], { index, count }: ShardGroup): Shard[] => {
  const loads = Array.from({ length: count }, () => 0)
  return shards.filter((shard) => {
    const target = loads.indexOf(Math.min(...loads))
    loads[target] += shard.estimatedSeconds
    return target === index - 1
  })
}

const prepareShardDir = async (): Promise<{ path: string; cleanup: () => Promise<void> }> => {
  const configured = Deno.env.get("CATA_TEST_SHARD_DIR")
  if (configured) {
    await emptyDir(configured)
    return { path: configured, cleanup: async () => {} }
  }
  const path = await Deno.makeTempDir({
    dir: Deno.env.get("RUNNER_TEMP") ?? "/tmp",
    prefix: "cata-test-shards.",
  })
  return { path, cleanup: async () => await Deno.remove(path, { recursive: true }) }
}

const writeShardFiles = async (shardDir: string, shards: Shard[]): Promise<void> => {
  await ensureDir(shardDir)
  await Promise.all(
    shards.map((shard) =>
      Deno.writeTextFile(join(shardDir, shard.name), `${shard.filters.join("\n")}\n`)
    ),
  )
}

const discoverTags = async (
  options: Options & { jobs: number; nonSlowShards: number },
  shardDir: string,
) => {
  const testOpts = ensureFilenameTags(options.testOpts)
  const discoveryEnv = {
    CATA_TEST_COMPUTE_ACCELERATION: Deno.env.get("CATA_TEST_COMPUTE_ACCELERATION") ?? "cpu",
  }
  const all = await commandOutput(options.testBin, [
    ...testOpts,
    `--user-dir=${join(shardDir, "discovery")}`,
    "--list-tags",
    "~[slow] ~[.]",
  ], discoveryEnv)
  if (all.stderr) {
    console.error(all.stderr)
  }
  const slow = await commandOutput(
    options.testBin,
    [
      ...testOpts,
      `--user-dir=${join(shardDir, "slow-discovery")}`,
      "--list-tags",
      "[slow] ~starting_items",
    ],
    discoveryEnv,
  )
  if (slow.stderr) {
    console.error(slow.stderr)
  }
  return { allTags: extractFileTags(all.stdout), slowTags: extractFileTags(slow.stdout), testOpts }
}

const runShard = async (
  options: Options & { jobs: number; nonSlowShards: number },
  testOpts: string[],
  shard: Shard,
): Promise<number> => {
  const explicitCompute = Deno.env.get("CATA_TEST_COMPUTE_ACCELERATION")
  const compute = explicitCompute ??
    (shard.compute === "gpu_software"
      ? Deno.env.get("CATA_TEST_VISIBILITY_COMPUTE_ACCELERATION") ?? "gpu_software"
      : "cpu")
  const userDirPrefix = Deno.env.get("CATA_TEST_USER_DIR_PREFIX") ?? "test_user_dir"
  const userDir = `${userDirPrefix}_${shard.name}`
  const filter = shard.filters.join(",")
  const start = Date.now()
  console.log(`Starting shard ${shard.name} with ${compute} compute`)
  const result = await commandOutput(options.testBin, [
    ...testOpts,
    `--user-dir=${userDir}`,
    filter,
  ], { CATA_TEST_COMPUTE_ACCELERATION: compute })
  const elapsed = Math.round((Date.now() - start) / 1000)
  const output = `${result.stdout.trimEnd()}\n${result.stderr.trimEnd()}`.trim()
  const finished = `Finished shard ${shard.name} in ${elapsed}s with status ${result.code}`
  const ci = Deno.env.get("GITHUB_ACTIONS") === "true"
  if (result.code === 0) {
    console.log(ci ? `::group::${finished}\n${output}\n::endgroup::` : `${output}\n${finished}`)
    return 0
  }
  const summary = [
    ...extractFailureLines(output),
    `${finished}. Rerun: ${rerunCommand(basename(options.testBin), filter, output)}`,
  ].join("\n")
  console.log(`${output}\n${finished}`)
  console.log(
    ci ? `::error title=Test shard ${shard.name} failed::${escapeWorkflowData(summary)}` : summary,
  )
  return result.code
}

/** Builds a command that reruns one shard with the seed of its failed run. */
export const rerunCommand = (testBin: string, filter: string, output: string): string => {
  const seed = output.match(/Randomness seeded to: (\d+)/)?.[1]
  return [testBin, "-#", ...(seed ? [`--rng-seed ${seed}`] : []), `"${filter}"`].join(" ")
}

const failureLinePattern =
  /Failed test case: |: FAILED:|^ERROR |\(continued from above\) ERROR:|Terminated: |test cases:.*failed|Treating result as failure/

/**
 * Picks the lines that name the failed test and its error from one shard's test output.
 * Test names and errors come first, so many failed assertions cannot push them out of the cap.
 */
export const extractFailureLines = (output: string): string[] => {
  const lines = [
    ...new Set(
      output.replaceAll(/\x1b\[[0-9;]*m/g, "").split(/\r?\n/)
        .map((line) => line.trim().replace(/^\d\d:\d\d:\d\d\.\d+ /, ""))
        .filter((line) =>
          failureLinePattern.test(line) && !line.endsWith("(error message will follow backtrace)")
        ),
    ),
  ]
  const isAssertion = (line: string) => line.includes(": FAILED:")
  return [...lines.filter((line) => !isAssertion(line)), ...lines.filter(isAssertion)].slice(0, 30)
}

/** Escapes text for the message part of a GitHub Actions workflow command. */
const escapeWorkflowData = (text: string): string =>
  text.replaceAll("%", "%25").replaceAll("\r", "%0D").replaceAll("\n", "%0A")

const run = async (options: Options): Promise<number> => {
  const parsed = await normalizedOptions(options)
  if (!["auto", "file-tags", "tiles", "legacy"].includes(parsed.mode)) {
    throw new Error(`Unknown shard mode: ${parsed.mode}`)
  }
  const mode = parsed.mode === "legacy" ? "legacy" : "file-tags"
  const shardDir = await prepareShardDir()
  try {
    if (mode === "legacy") {
      const shard: Shard = {
        name: "00-legacy",
        filters: ["[slow] ~starting_items,~[slow] ~[.],starting_items"],
        estimatedSeconds: 1,
        compute: "cpu",
      }
      if (parsed.dryRun) {
        console.log(`${shard.name}: ${shard.filters.join(",")}`)
        return 0
      }
      return await runShard(parsed, parsed.testOpts, shard)
    }

    const { allTags, slowTags, testOpts } = await discoverTags(parsed, shardDir.path)
    const shards = selectShardGroup(
      buildShardPlan(allTags, slowTags, parsed.nonSlowShards, parsed.slowShards),
      parsed.shardGroup,
    )
    await writeShardFiles(shardDir.path, shards)
    if (parsed.dryRun) {
      for (const shard of shards.toSorted((a, b) => a.name.localeCompare(b.name))) {
        console.log(`${basename(shard.name)}: ${shard.filters.join(",")}`)
      }
      return 0
    }

    let status = 0
    for await (
      const code of pooledMap(parsed.jobs, shards, (shard) => runShard(parsed, testOpts, shard))
    ) {
      if (code !== 0 && status === 0) {
        status = code
      }
    }
    return status
  } finally {
    await shardDir.cleanup()
  }
}

Deno.test("extractFailureLines keeps test name and error, drops passing output and backtrace", () => {
  const stdout = [
    "\x1b[1;32mAll tests passed\x1b[0m (4722604 assertions in 126 test cases)",
    "Failed test case: spell effect - summon (error logged)",
    "Treating result as failure due to error logged during tests.",
  ]
  const stderr = [
    "04:04:24.468 ERROR DEBUGMSG : monfaction.cpp:46 [id] (error message will follow backtrace)",
    "    cata_test-tiles(+0x4df6a4a) [0x55d39f116a4a]",
    "(continued from above) ERROR: invalid monfaction id null",
    "04:04:25.001 ERROR DEBUGMSG : monfaction.cpp:46 [id] invalid monfaction id null",
    "04:04:26.001 ERROR DEBUGMSG : monfaction.cpp:46 [id] invalid monfaction id null",
    "04:04:27.001 ERROR GAME : map.cpp:9 [f] bad map",
  ]
  assertEquals(extractFailureLines([...stdout, ...stderr].join("\n")), [
    "Failed test case: spell effect - summon (error logged)",
    "Treating result as failure due to error logged during tests.",
    "(continued from above) ERROR: invalid monfaction id null",
    "ERROR DEBUGMSG : monfaction.cpp:46 [id] invalid monfaction id null",
    "ERROR GAME : map.cpp:9 [f] bad map",
  ])
})

Deno.test("extractFailureLines keeps test name and error when 40 assertions fail", () => {
  const asserts = Array.from({ length: 40 }, (_, i) => `a_test.cpp:${i}: FAILED:`)
  const output = [...asserts, "Failed test case: a (assertion failed)", "12:00:00.000 ERROR : x"]
  const lines = extractFailureLines(output.join("\n"))
  assertEquals(lines.length, 30)
  assertEquals(lines.slice(0, 3), [
    "Failed test case: a (assertion failed)",
    "ERROR : x",
    "a_test.cpp:0: FAILED:",
  ])
})

Deno.test("rerunCommand adds filename tags and the seed of the failed run", () => {
  assertEquals(
    rerunCommand("cata_test-tiles", "~[slow] ~[.] [#map_test]", "Randomness seeded to: 1794888166"),
    `cata_test-tiles -# --rng-seed 1794888166 "~[slow] ~[.] [#map_test]"`,
  )
})

Deno.test("extractFileTags returns sorted unique file tags", () => {
  assertEquals(extractFileTags("x [#b_test] [foo] [#a_test] [#data_vars] [#b_test]"), [
    "[#a_test]",
    "[#b_test]",
    "[#data_vars]",
  ])
})

Deno.test("buildShardPlan keeps visibility out of CPU shards", () => {
  const shards = buildShardPlan(["[#vision_test]", "[#map_test]"], [], 2, 1)
  const cpuFilters = shards.filter((shard) => shard.name.endsWith("cpu")).flatMap((
    shard,
  ) => shard.filters)
  assertEquals(cpuFilters.some((filter) => filter.includes("vision_test")), false)
  assertEquals(cpuFilters.some((filter) => filter.includes("map_test")), true)
})

Deno.test("buildShardPlan keeps visibility on its GPU shard", () => {
  const shards = buildShardPlan(["[#enchantment_test]", "[#tiny_test]"], [], 2, 1)
  const visibility = shards.find((shard) => shard.name === "20-visibility")
  assertEquals(visibility?.compute, "gpu_software")
})

Deno.test("selectShardGroup gives every shard to exactly one group", () => {
  const shards = buildShardPlan(["[#enchantment_test]", "[#map_test]", "[#tiny_test]"], [], 6, 1)
  const groups = [1, 2, 3].map((index) => selectShardGroup(shards, { index, count: 3 }))
  assertEquals(
    groups.flat().map((shard) => shard.name).toSorted(),
    shards.map((s) => s.name).toSorted(),
  )
  assertEquals(groups.every((group) => group.length > 0), true)
})

Deno.test("parseShardGroup rejects an index above the group count", () => {
  assertEquals(parseShardGroup("2/3"), { index: 2, count: 3 })
  assertThrows(() => parseShardGroup("4/3"))
  assertThrows(() => parseShardGroup("0/3"))
})

if (import.meta.main) {
  try {
    const { options, args, literal } = await new Command()
      .name("run-test-shards")
      .description("Run Cataclysm: Bright Nights tests as filename-tag shards")
      .option("--mode <mode:string>", "auto, file-tags, tiles, or legacy", { default: "auto" })
      .option("--jobs <jobs:string>", "concurrent shard jobs, or auto", { default: "auto" })
      .option("--slow-shards <slowShards:string>", "accepted for compatibility", { default: "4" })
      .option("--non-slow-shards <nonSlowShards:string>", "generated CPU shards, or auto", {
        default: "auto",
      })
      .option("--shard-group <shardGroup:string>", "run only group i of n, for example 2/3", {
        default: "1/1",
      })
      .option("--dry-run", "print shard filters without running tests")
      .arguments("[testBin:string] [...testOpts:string]")
      .parse(Deno.args)
    const jobs = options.jobs === "auto" ? "auto" : parsePositiveInt("--jobs", options.jobs)
    const nonSlowShards = options.nonSlowShards === "auto"
      ? "auto"
      : parsePositiveInt("--non-slow-shards", options.nonSlowShards)
    const testOpts = [
      ...args.slice(1).filter((arg): arg is string => arg !== undefined),
      ...literal,
    ]
    Deno.exit(
      await run({
        mode: options.mode as Mode,
        jobs,
        slowShards: parsePositiveInt("--slow-shards", options.slowShards),
        nonSlowShards,
        shardGroup: parseShardGroup(options.shardGroup),
        dryRun: Boolean(options.dryRun),
        testBin: args[0] ?? defaultTestBin,
        testOpts: testOpts.length > 0 ? testOpts : defaultTestOpts,
      }),
    )
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error)
    console.error(`Error: ${message}`)
    Deno.exit(1)
  }
}
