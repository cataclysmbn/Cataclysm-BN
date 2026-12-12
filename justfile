set shell := ["bash", "-eu", "-o", "pipefail", "-c"]

preset := if os() == "macos" { "osx-arm-slim" } else { "linux-full" }

default:
    @just --list

# Build the game, or its tests with --tests: just build [tiles|curses|all] [--tests] [--no-sound].
[positional-arguments]
build *args:
    #!/usr/bin/env bash
    set -euo pipefail
    frontend=tiles sound=ON tests=false dir=out/build/{{preset}}
    for arg in "$@"; do
        case $arg in
            tiles | curses | all) frontend=$arg ;;
            --tests) tests=true ;;
            --no-sound) sound=OFF ;;
            # For just run and just test: reuse the sound setting of the last build to avoid a full rebuild.
            --keep-sound) sound=keep ;;
            *) echo "usage: just build [tiles|curses|all] [--tests] [--no-sound]" >&2; exit 2 ;;
        esac
    done
    tiles=cataclysm-bn-tiles curses=cataclysm-bn
    if $tests; then tiles=cata_test-tiles curses=cata_test; fi
    case $frontend in
        tiles) targets=$tiles ;;
        curses) targets=$curses ;;
        all) targets="$tiles $curses" ;;
    esac
    # Drop ccache masquerade dirs so clang resolves to one path in every shell. The preset's ccache launcher still
    # wraps the compiler.
    PATH=$(tr : '\n' <<<"$PATH" | sed '\#/ccache$#d' | paste -sd: -)
    cache=$dir/CMakeCache.txt stamp=$dir/just-configured.stamp
    if [[ $sound == keep ]]; then
        cached=$( (sed -n 's/^SOUND:BOOL=//p' "$cache" 2>/dev/null || true) | tr a-z A-Z)
        [[ $cached =~ ^(OFF|FALSE|NO|N|0)$ ]] && sound=OFF || sound=ON
    fi
    # Each configure writes the commit and build time to src/version.h, and the game then relinks. Configure only when
    # the version, the date, the options, XDG_DATA_HOME or the presets differ from the last configure. The stamp file
    # records them.
    version=$(git describe --tags --always --match "[0-9A-Z]*.[0-9A-Z]*" 2>/dev/null || true)
    key="$version $(date +%Y-%m-%d) SOUND=$sound XDG_DATA_HOME=${XDG_DATA_HOME:-}"
    configure() {
        cmake --preset {{preset}} -B "$dir" -DTILES=ON -DCURSES=ON -DSOUND="$sound" > /dev/null &&
            echo "$key" > "$stamp"
    }
    configured() {
        [[ -f $cache && -f $stamp && $(< "$stamp") == "$key" && CMakePresets.json -ot $stamp ]] || return 1
        [[ ! -f CMakeUserPresets.json || CMakeUserPresets.json -ot $stamp ]] || return 1
        local c=$(< "$cache")
        [[ $c == *$'\nTILES:BOOL=ON\n'* && $c == *$'\nCURSES:BOOL=ON\n'* && $c == *$'\nSOUND:BOOL='$sound$'\n'* ]]
    }
    configured || configure
    # When the compiler path changes, CMake deletes the cache and configures without the preset values.
    configured || configure
    cmake --build "$dir" --target $targets
    echo "binaries: $dir/$($tests && echo tests || echo src)"

# Build and run this checkout's game: just run [tiles|curses] [game args...].
[positional-arguments]
run frontend="tiles" *args:
    #!/usr/bin/env bash
    set -euo pipefail
    case $1 in
        tiles) bin=cataclysm-bn-tiles ;;
        curses) bin=cataclysm-bn ;;
        *) echo "usage: just run [tiles|curses] [game args...]" >&2; exit 2 ;;
    esac
    {{ quote(just_executable()) }} build "$1" --keep-sound
    bin=out/build/{{preset}}/src/$bin
    shift
    exec "$bin" "$@"

# Build and run this checkout's tests off-screen: just test [tiles|curses] [Catch2 args...].
[positional-arguments]
test frontend="tiles" *args:
    #!/usr/bin/env bash
    set -euo pipefail
    case $1 in
        tiles) bin=cata_test-tiles ;;
        curses) bin=cata_test ;;
        *) echo "usage: just test [tiles|curses] [Catch2 args...]" >&2; exit 2 ;;
    esac
    {{ quote(just_executable()) }} build "$1" --tests --keep-sound
    bin=out/build/{{preset}}/tests/$bin
    shift
    # Use the GPU when the PC has one, else the CPU. Set CATA_TEST_COMPUTE_ACCELERATION to choose a backend.
    export CATA_TEST_COMPUTE_ACCELERATION=${CATA_TEST_COMPUTE_ACCELERATION:-auto}
    exec env -u SDL_VIDEODRIVER SDL_VIDEO_DRIVER=offscreen "$bin" -w NoTests "$@"

# Format the staged files, every file (--all) or the given files.
fmt *ARGS:
    build-scripts/fmt.sh {{ARGS}}

fmt-return *PATHS:
    build-scripts/format-trailing-return.sh {{PATHS}}

# Use `auto` for declarations whose type the initializer already names.
fmt-auto *PATHS:
    TIDY_CHECK=modernize-use-auto build-scripts/format-trailing-return.sh {{PATHS}}

# Serve the docs site at http://localhost:3000 and rebuild on change. Needs mdbook.
docs:
    build-scripts/fetch-highlight-js.sh
    mdbook serve docs

lint: lint-json lint-dialogue

lint-json:
    build-scripts/lint-json.sh

lint-dialogue:
    tools/dialogue_validator.py data/json/npcs/* data/json/npcs/*/* data/json/npcs/*/*/*

hooks-setup:
    prek install

# Download loading screen images into data/.
loading-screens:
    build-scripts/fetch-loading-screens.sh

# Download and launch a PR tiles build: just playtest [--os OS] <PR URL>.
[positional-arguments]
playtest *args:
    deno run --allow-read --allow-write --allow-run --allow-env scripts/playtest.ts "$@"

# Turn an asciinema recording into a PR capture: just term-capture render|frames|encode ...
[positional-arguments, no-cd]
term-capture *args:
    uv run {{ quote(justfile_directory() / "scripts/term_capture.py") }} "$@"

# Download the latest .po files from Transifex (needs `tx` and TX_TOKEN): just pull-po [LANG,...].
pull-po *LANGS:
    tx pull --force {{ if LANGS == '' { '--all' } else { '--languages ' + replace(LANGS, ' ', ',') } }}

check: lint
