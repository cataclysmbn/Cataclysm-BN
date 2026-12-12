#!/usr/bin/env bash
set -euo pipefail

repo_root="$(git rev-parse --show-toplevel)"
cd "$repo_root"

usage() {
    cat >&2 <<'USAGE'
usage: build-scripts/fmt.sh [--all|--stdin path|files...]
  no arguments  format the staged files
  --all         format every file
  files...      format these files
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
    -*)
        usage
        exit 2
        ;;
    *)
        mode=files
        ;;
esac

if (( $# > 0 )) && [[ "$mode" == all ]]; then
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
    # dprint applies its excludes only to the absolute path of a file that exists.
    if [[ -e "$file" ]]; then
        file="$(realpath -- "$file")"
    fi
    exec dprint fmt --stdin "$file"
fi

if [[ "$mode" == files ]]; then
    cpp_files=()
    other_files=()
    for file in "$@"; do
        case "$file" in
            *.cpp|*.h|*.hpp) cpp_files+=( "$file" ) ;;
            *) other_files+=( "$file" ) ;;
        esac
    done
    if (( ${#cpp_files[@]} > 0 )); then
        build-scripts/format-cpp.sh "${cpp_files[@]}"
    fi
    if (( ${#other_files[@]} > 0 )); then
        dprint fmt --allow-no-files "${other_files[@]}"
    fi
    exit 0
fi

cpp_files=()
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
    if ! git rev-parse -q --verify MERGE_HEAD >/dev/null; then
        build-scripts/rename-new-json.sh --cached
    fi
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
            *.css|*.js|*.json|*.jsonc|*.lua|*.md|*.ts|*.yml)
                append_stage_file "$file"
                ;;
        esac
    done < <(staged_files)
fi

if [[ "$mode" == all ]]; then
    dprint fmt
    build-scripts/format-cpp.sh
else
    dprint fmt --staged --allow-no-files
    if (( ${#cpp_files[@]} > 0 )); then
        build-scripts/format-cpp.sh "${cpp_files[@]}"
    fi
    if (( ${#stage_files[@]} > 0 )); then
        git add -f -- "${stage_files[@]}"
    fi
fi
