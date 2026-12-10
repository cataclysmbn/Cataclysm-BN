set shell := ["bash", "-eu", "-o", "pipefail", "-c"]

preset := if os() == "macos" { "osx-arm-slim" } else { "linux-full" }

default:
    @just --list

# Build the game and its tests: just build [tiles|curses|all] [--no-sound].
[positional-arguments]
build *args:
    #!/usr/bin/env bash
    set -euo pipefail
    frontend=tiles sound=ON dir=out/build/{{preset}}
    for arg in "$@"; do
        case $arg in
            tiles | curses | all) frontend=$arg ;;
            --no-sound) sound=OFF ;;
            *) echo "usage: just build [tiles|curses|all] [--no-sound]" >&2; exit 2 ;;
        esac
    done
    tiles="cataclysm-bn-tiles cata_test-tiles" curses="cataclysm-bn cata_test"
    case $frontend in
        tiles) targets=$tiles ;;
        curses) targets=$curses ;;
        all) targets="$tiles $curses" ;;
    esac
    # Drop ccache masquerade dirs so clang resolves to one path in every shell. The preset's ccache launcher still
    # wraps the compiler.
    PATH=$(tr : '\n' <<<"$PATH" | sed '\#/ccache$#d' | paste -sd: -)
    configure() { cmake --preset {{preset}} -B "$dir" -DTILES=ON -DCURSES=ON -DSOUND="$sound" > /dev/null; }
    configure
    # When the compiler path changes, CMake deletes the cache and configures without the preset values.
    cache=$dir/CMakeCache.txt
    [[ -f $cache && $(< "$cache") == *TILES:BOOL=ON* ]] || configure
    cmake --build "$dir" --target $targets
    echo "binaries: $dir/src, tests: $dir/tests"

# Run this checkout's game, building it first if missing: just run [tiles|curses] [game args...].
[positional-arguments]
run frontend="tiles" *args:
    #!/usr/bin/env bash
    set -euo pipefail
    case $1 in
        tiles) bin=cataclysm-bn-tiles ;;
        curses) bin=cataclysm-bn ;;
        *) echo "usage: just run [tiles|curses] [game args...]" >&2; exit 2 ;;
    esac
    bin=out/build/{{preset}}/src/$bin
    [[ -x $bin ]] || {{ quote(just_executable()) }} build "$1"
    shift
    exec "$bin" "$@"

# Run this checkout's tests off-screen, building them first if missing: just test [tiles|curses] [Catch2 args...].
[positional-arguments]
test frontend="tiles" *args:
    #!/usr/bin/env bash
    set -euo pipefail
    case $1 in
        tiles) bin=cata_test-tiles ;;
        curses) bin=cata_test ;;
        *) echo "usage: just test [tiles|curses] [Catch2 args...]" >&2; exit 2 ;;
    esac
    bin=out/build/{{preset}}/tests/$bin
    [[ -x $bin ]] || {{ quote(just_executable()) }} build "$1"
    shift
    # Use the GPU when the PC has one, else the CPU. Set CATA_TEST_COMPUTE_ACCELERATION to choose a backend.
    export CATA_TEST_COMPUTE_ACCELERATION=${CATA_TEST_COMPUTE_ACCELERATION:-auto}
    exec env -u SDL_VIDEODRIVER SDL_VIDEO_DRIVER=offscreen "$bin" -w NoTests "$@"

fmt *ARGS:
    build-scripts/fmt.sh {{ARGS}}

fmt-cpp *FILES:
    build-scripts/fmt.sh cpp {{FILES}}

fmt-json *FILES:
    build-scripts/fmt.sh json {{FILES}}

fmt-return *PATHS:
    build-scripts/format-trailing-return.sh {{PATHS}}

# Use `auto` for declarations whose type the initializer already names.
fmt-auto *PATHS:
    TIDY_CHECK=modernize-use-auto build-scripts/format-trailing-return.sh {{PATHS}}

fmt-docs:
    build-scripts/fmt.sh docs

# Serve the docs site at http://localhost:3000 and rebuild on change. Needs mdbook.
docs:
    build-scripts/fetch-highlight-js.sh
    mdbook serve docs

fmt-lua:
    build-scripts/fmt.sh lua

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
