import { assertEquals } from "@std/assert"
import { addedLines, findContentIds, jsonIds } from "./check_test_data_ids.ts"

Deno.test("jsonIds reads id and alias strings and lists", () => {
  const text = JSON.stringify([
    { id: "ARMOR_ELECTRIC", alias: ["ARMOR_ELEC"] },
    { id: "base_gun", alias: "old_gun" },
    { type: "MIGRATION" },
  ])
  assertEquals(jsonIds(text), ["ARMOR_ELECTRIC", "ARMOR_ELEC", "base_gun", "old_gun"])
})

Deno.test("jsonIds reads a .jsonc file with comments and trailing commas", () => {
  const text = '[\n  // a rock\n  { "id": "rock", "alias": ["stone",], },\n]\n'
  assertEquals(jsonIds(text), ["rock", "stone"])
})

Deno.test("addedLines reports new line numbers per file and skips removed lines", () => {
  const diff = [
    "+++ b/tests/a_test.cpp",
    "@@ -3,0 +4,2 @@",
    '+item( "rock" );',
    '+item( "test_rock" );',
    "+++ b/tests/b_test.cpp",
    "@@ -10 +10 @@",
    '-old( "x" );',
    '+new( "y" );',
  ].join("\n")
  assertEquals(addedLines(diff), [
    { file: "tests/a_test.cpp", line: 4, text: 'item( "rock" );' },
    { file: "tests/a_test.cpp", line: 5, text: 'item( "test_rock" );' },
    { file: "tests/b_test.cpp", line: 10, text: 'new( "y" );' },
  ])
})

/** Runs the script without permission to start git, so only an exit before `git diff` passes. */
const runWithMessage = async (text: string) => {
  const message = await Deno.makeTempFile()
  await Deno.writeTextFile(message, text)
  const script = new URL("./check_test_data_ids.ts", import.meta.url).pathname
  const { code } = await new Deno.Command(Deno.execPath(), {
    args: ["run", "--allow-read", script, message],
    stderr: "null",
  }).output()
  await Deno.remove(message)
  return code
}

Deno.test("skips git diff when the commit message has a Skip-Test-Data trailer", async () => {
  assertEquals(await runWithMessage("test: x\n\nSkip-Test-Data: checks core balance\n"), 0)
  assertEquals(await runWithMessage("test: x\n\nskip-test-data:\tchecks core balance\n"), 0)
})

Deno.test("runs git diff when the Skip-Test-Data trailer has no reason", async () => {
  assertEquals(await runWithMessage("test: x\n\nSkip-Test-Data:\n") !== 0, true)
  assertEquals(await runWithMessage("test: x\n") !== 0, true)
})

Deno.test("findContentIds flags content ids, skips TEST_DATA ids, digits, and plain strings", () => {
  const lines = [
    { file: "tests/a_test.cpp", line: 4, text: 'CHECK( get( "ARMOR_ELECTRIC" ) == "Affects" );' },
    { file: "tests/a_test.cpp", line: 5, text: 'item( "rock" ); item( "test_rock" );' },
    { file: "tests/a_test.cpp", line: 6, text: 'override_option( "TIME_ACTION_SCALE", "50" );' },
  ]
  const errors = findContentIds({
    lines,
    contentIds: new Set(["ARMOR_ELECTRIC", "rock", "50"]),
    testIds: new Set(["rock", "test_rock"]),
  })
  assertEquals(errors, [
    'tests/a_test.cpp:4: "ARMOR_ELECTRIC" is a game content id. Use a TEST_DATA id.',
  ])
})

const coreLine = 'item( "core_jeans" );\n'

/**
 * Makes a git repository where data/json defines "core_jeans" and tests/a_test.cpp has
 * 20 comment lines. Runs `change` in it and returns the exit code and stderr of the script.
 * Sets GIT_* variables so that git uses only this repository, without user or hook config.
 */
const runInRepo = async (
  change: (git: (...args: string[]) => Promise<void>, dir: string) => Promise<void>,
) => {
  const dir = await Deno.makeTempDir()
  const env = {
    GIT_DIR: `${dir}/.git`,
    GIT_WORK_TREE: dir,
    GIT_INDEX_FILE: `${dir}/.git/index`,
    GIT_CONFIG_GLOBAL: "/dev/null",
    GIT_CONFIG_NOSYSTEM: "1",
  }
  const git = async (...args: string[]) => {
    const out = await new Deno.Command("git", {
      args: ["-c", "user.name=t", "-c", "user.email=t@t", ...args],
      cwd: dir,
      env,
    }).output()
    if (!out.success) throw new Error(new TextDecoder().decode(out.stderr))
  }
  try {
    for (const sub of ["data/json", "data/mods/TEST_DATA", "src", "tests"]) {
      await Deno.mkdir(`${dir}/${sub}`, { recursive: true })
    }
    await Deno.writeTextFile(`${dir}/data/json/a.json`, '[{ "id": "core_jeans", "type": "ARMOR" }]')
    await Deno.writeTextFile(`${dir}/tests/a_test.cpp`, "// line\n".repeat(20))
    await git("init", "-q", "-b", "main")
    await git("add", ".")
    await git("commit", "-q", "-m", "init")
    await change(git, dir)
    const script = new URL("./check_test_data_ids.ts", import.meta.url).pathname
    const { code, stderr } = await new Deno.Command(Deno.execPath(), {
      args: ["run", "--allow-read", "--allow-run=git", script],
      cwd: dir,
      env,
    }).output()
    return { code, stderr: new TextDecoder().decode(stderr) }
  } finally {
    await Deno.remove(dir, { recursive: true })
  }
}

Deno.test("flags a core id added to a renamed test file", async () => {
  const { code, stderr } = await runInRepo(async (git, dir) => {
    await git("mv", "tests/a_test.cpp", "tests/b_test.cpp")
    await Deno.writeTextFile(`${dir}/tests/b_test.cpp`, coreLine, { append: true })
    await git("add", "tests/b_test.cpp")
  })
  assertEquals([code, stderr], [
    1,
    'tests/b_test.cpp:21: "core_jeans" is a game content id. Use a TEST_DATA id.\n',
  ])
})

Deno.test("skips a merge that brings in a core id from another branch", async () => {
  const { code, stderr } = await runInRepo(async (git, dir) => {
    await git("switch", "-q", "-c", "other")
    await Deno.writeTextFile(`${dir}/tests/a_test.cpp`, coreLine, { append: true })
    await git("commit", "-q", "-am", "other")
    await git("switch", "-q", "main")
    await Deno.writeTextFile(`${dir}/src/a.cpp`, "\n")
    await git("add", "src/a.cpp")
    await git("commit", "-q", "-m", "main")
    await git("merge", "-q", "--no-ff", "--no-commit", "other")
  })
  assertEquals([code, stderr], [0, ""])
})
