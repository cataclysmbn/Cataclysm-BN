#!/usr/bin/env -S deno run --allow-read --allow-run=git

/**
 * @module
 *
 * Reports game content ids in new lines of `tests/` and exits 1 if it finds one.
 * Use `data/mods/TEST_DATA` ids in tests, so that a contributor can edit game content
 * without a test failure. Ids quoted in `src/` are allowed because the engine needs them.
 *
 * Usage: `check_test_data_ids.ts [commit message file]`. It checks the staged changes.
 * To skip the check for one commit, add a `Skip-Test-Data: <reason>` trailer
 * to the commit message.
 */

import { walk } from "@std/fs"
import { parse } from "@std/jsonc"

export type AddedLine = { file: string; line: number; text: string }

const toList = (value: unknown): string[] =>
  typeof value === "string"
    ? [value]
    : Array.isArray(value)
    ? value.filter((x) => typeof x === "string")
    : []

/** Returns every `id` and `alias` of the objects in one JSON or JSONC file. */
export const jsonIds = (text: string): string[] => {
  const parsed: unknown = parse(text)
  return (Array.isArray(parsed) ? parsed : [parsed])
    .flatMap((obj) => [obj?.id, obj?.alias].flatMap(toList))
}

/** Returns the `+` lines of a `git diff -U0` output with their new line numbers. */
export const addedLines = (diff: string): AddedLine[] => {
  let file = ""
  let line = 0
  return diff.split("\n").flatMap((text) => {
    if (text.startsWith("+++ b/")) file = text.slice(6).replace(/\t$/, "")
    else if (text.startsWith("@@")) line = Number(text.match(/\+(\d+)/)?.[1] ?? 0)
    else if (text.startsWith("+")) return [{ file, line: line++, text: text.slice(1) }]
    return []
  })
}

/**
 * Returns one message per quoted id that `contentIds` has and `testIds` does not.
 * Skips strings of digits such as `"50"`: tests use them as option values, not as ammo type ids.
 */
export const findContentIds = (
  { lines, contentIds, testIds }: {
    lines: AddedLine[]
    contentIds: Set<string>
    testIds: Set<string>
  },
): string[] =>
  lines.flatMap(({ file, line, text }) =>
    [...text.matchAll(/"([\w-]+)"/g)]
      .map(([, id]) => id)
      .filter((id) => !/^\d+$/.test(id) && contentIds.has(id) && !testIds.has(id))
      .map((id) => `${file}:${line}: "${id}" is a game content id. Use a TEST_DATA id.`)
  )

const collectIds = async (root: string, skip?: string): Promise<Set<string>> => {
  const ids = new Set<string>()
  for await (const { path } of walk(root, { exts: [".json", ".jsonc"], includeDirs: false })) {
    if (skip && path.startsWith(skip)) continue
    try {
      jsonIds(await Deno.readTextFile(path)).forEach((id) => ids.add(id))
    } catch { /* skip files that are not JSON data */ }
  }
  return ids
}

if (import.meta.main) {
  const [messageFile] = Deno.args
  if (messageFile && (await Deno.readTextFile(messageFile)).match(/^Skip-Test-Data:[ \t]*\S/im)) {
    Deno.exit(0)
  }
  const git = (...args: string[]) => new Deno.Command("git", { args }).output()
  // A merge commit brings in test lines that other commits added. Do not check them again.
  if ((await git("rev-parse", "-q", "--verify", "MERGE_HEAD")).success) Deno.exit(0)
  const diff = await git(
    ...["diff", "--cached", "-U0", "--diff-filter=d", "--no-color", "--no-ext-diff"],
    ...["--src-prefix=a/", "--dst-prefix=b/", "--", "tests/"],
  )
  if (!diff.success) throw new Error(new TextDecoder().decode(diff.stderr))
  const lines = addedLines(new TextDecoder().decode(diff.stdout))
  if (lines.length === 0) Deno.exit(0)
  const testIds = await collectIds("data/mods/TEST_DATA")
  const engineIds = new Set<string>()
  for await (const { path } of walk("src", { exts: [".cpp", ".h"], includeDirs: false })) {
    for (const [, id] of (await Deno.readTextFile(path)).matchAll(/"([\w-]+)"/g)) engineIds.add(id)
  }
  const contentIds = new Set(
    [...await collectIds("data/json"), ...await collectIds("data/mods", "data/mods/TEST_DATA")]
      .filter((id) => !engineIds.has(id)),
  )
  const errors = findContentIds({ lines, contentIds, testIds })
  errors.forEach((error) => console.error(error))
  Deno.exit(errors.length ? 1 : 0)
}
