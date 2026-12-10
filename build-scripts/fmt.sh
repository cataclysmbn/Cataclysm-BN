#!/usr/bin/env bash
set -euo pipefail

repo_root="$(git rev-parse --show-toplevel)"
cd "$repo_root"

usage() {
    cat >&2 <<'USAGE'
usage: build-scripts/fmt.sh [--all|cpp [--all|files...]|json [--all|files...]|docs|lua|--stdin path]
USAGE
}

mode=staged
case "${1:-}" in
    "")
        ;;
    --all)
        mode=all
        shift
        ;;
    --stdin)
        mode=stdin
        shift
        ;;
    cpp|json|docs|lua)
        mode="$1"
        shift
        ;;
    *)
        usage
        exit 2
        ;;
esac

if (( $# > 0 )) && [[ "$mode" != cpp && "$mode" != json && "$mode" != stdin ]]; then
    usage
    exit 2
fi

# Print stdin formatted as the repository file at the given path.
if [[ "$mode" == stdin ]]; then
    if (( $# != 1 )); then
        usage
        exit 2
    fi
    file="$1"
    if [[ "$file" == *.cpp || "$file" == *.h || "$file" == *.hpp ]]; then
        exec build-scripts/format-cpp.sh --stdin "$file"
    fi
    # deno and dprint apply their include and exclude rules only to files, so format a copy at the same path.
    copy=out/fmt-stdin
    mkdir -p "$copy/$(dirname "$file")"
    cp deno.jsonc deno.lock dprint.json "$copy"
    cat > "$copy/$file"
    (
        cd "$copy"
        deno fmt -q --permit-no-files
        if [[ "$file" == *.lua ]]; then
            deno task -q dprint fmt
        fi
    ) >&2
    if [[ "$file" == *.json ]]; then
        exec build-scripts/format-json.sh --stdin "$file" < "$copy/$file"
    fi
    exec cat "$copy/$file"
fi

if [[ "$mode" == cpp ]]; then
    if (( $# == 1 )) && [[ "${1:-}" == "--all" ]]; then
        shift
    fi
    build-scripts/format-cpp.sh "$@"
    exit 0
fi

if [[ "$mode" == json ]]; then
    if (( $# == 1 )) && [[ "${1:-}" == "--all" ]]; then
        shift
    fi
    build-scripts/format-json.sh "$@"
    exit 0
fi

if [[ "$mode" == docs ]]; then
    deno fmt
    exit 0
fi

if [[ "$mode" == lua ]]; then
    deno task dprint fmt
    exit 0
fi

cpp_files=()
json_files=()
stage_files=()

append_stage_file() {
    local file="$1"
    for staged in "${stage_files[@]}"; do
        if [[ "$staged" == "$file" ]]; then
            return
        fi
    done
    stage_files+=( "$file" )
}

# Print staged files. In a merge, skip files that match a parent.
staged_files() {
    if ! git rev-parse -q --verify MERGE_HEAD >/dev/null; then
        git diff --cached --name-only --diff-filter=ACMR -z
        return
    fi
    comm -z -12 \
        <(git diff --cached --name-only --diff-filter=ACMR -z | sort -z) \
        <(git diff --cached --name-only --diff-filter=ACMR -z MERGE_HEAD | sort -z)
}

if [[ "$mode" == staged ]]; then
    while IFS= read -r -d '' file; do
        file="${file#./}"
        if [[ ! -f "$file" ]]; then
            continue
        fi

        case "$file" in
            *.cpp|*.h|*.hpp)
                cpp_files+=( "$file" )
                append_stage_file "$file"
                ;;
            *.json)
                if [[ "$file" != data/names/* ]]; then
                    json_files+=( "$file" )
                    append_stage_file "$file"
                fi
                ;;
            *.md|*.ts|*.lua)
                append_stage_file "$file"
                ;;
        esac
    done < <(staged_files)
fi

deno fmt
deno task dprint fmt

if [[ "$mode" == all ]]; then
    build-scripts/format-cpp.sh
    build-scripts/format-json.sh
else
    if (( ${#cpp_files[@]} > 0 )); then
        build-scripts/format-cpp.sh "${cpp_files[@]}"
    fi
    if (( ${#json_files[@]} > 0 )); then
        build-scripts/format-json.sh "${json_files[@]}"
    fi
    if (( ${#stage_files[@]} > 0 )); then
        git add -f -- "${stage_files[@]}"
    fi
fi
