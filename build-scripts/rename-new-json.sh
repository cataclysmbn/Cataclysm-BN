#!/usr/bin/env bash
# Rename the .json data files that a git diff adds or moves to .jsonc, which allows comments and
# trailing commas. A moved file keeps .json if git no longer finds the move after the JSONC
# formatting. Pass the arguments of `git diff`, e.g. `--cached` or a base commit.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"

moved=()
while IFS= read -r -d '' status && IFS= read -r -d '' file; do
    if [[ "$status" == R* ]]; then
        IFS= read -r -d '' file
    fi
    case "$file" in
        data/json/*.json | data/mods/*/*.json) git mv -- "$file" "${file}c" ;;
        *) continue ;;
    esac
    if [[ "$status" == R* ]]; then
        moved+=( "${file}c" )
    fi
done < <(git diff --name-status --diff-filter=AR --find-renames -z "$@")

if (( ${#moved[@]} == 0 )); then
    exit 0
fi

dprint fmt "${moved[@]}" >&2
git add -- "${moved[@]}"
declare -A still_moved=()
while IFS= read -r -d '' _ && IFS= read -r -d '' _ && IFS= read -r -d '' file; do
    still_moved[$file]=1
done < <(git diff --name-status --diff-filter=R --find-renames -z "$@")
for file in "${moved[@]}"; do
    if [[ -z "${still_moved[$file]:-}" ]]; then
        git mv -- "$file" "${file%c}"
        dprint fmt "${file%c}" >&2
        git add -- "${file%c}"
    fi
done
