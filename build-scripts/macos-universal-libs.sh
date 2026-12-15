#!/usr/bin/env bash
# Install the universal (arm64 and x86_64) libraries that a universal macOS build needs.
# Homebrew packages have only the runner's architecture. Get SDL3 from the official SDL framework
# DMGs and build ncurses from source.
# Usage: build-scripts/macos-universal-libs.sh <frameworks-dir> <ncurses-prefix>
set -euo pipefail

frameworks=$1
ncurses_prefix=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$frameworks"

# Keep these versions the same as the FetchContent versions in CMakeLists.txt.
for lib in SDL:SDL3:3.4.8 SDL_image:SDL3_image:3.4.4 SDL_ttf:SDL3_ttf:3.2.2 SDL_mixer:SDL3_mixer:3.2.0; do
    IFS=: read -r repo name version <<<"$lib"
    curl -fsSL --retry 3 -o "$work/$name.dmg" \
        "https://github.com/libsdl-org/$repo/releases/download/release-$version/$name-$version.dmg"
    hdiutil attach -nobrowse -readonly -mountpoint "$work/$name" "$work/$name.dmg" >/dev/null
    framework=$(find "$work/$name" -maxdepth 4 -type d -path "*/macos-arm64_x86_64/$name.framework")
    cp -R "$framework" "$frameworks/"
    hdiutil detach "$work/$name" >/dev/null
done
# Fix a misspelled variable in the SDL3_ttf 3.2.2 config. Without the fix, CMake looks for /SDL3_ttf.
sed -i '' 's/_sdl_ttf_framework_path/_sdl3_ttf_framework_path/' \
    "$frameworks/SDL3_ttf.framework/Versions/A/Resources/CMake/SDL3_ttfConfig.cmake"

ncurses_version=6.5
curl -fsSL --retry 3 "https://invisible-island.net/archives/ncurses/ncurses-$ncurses_version.tar.gz" |
    tar -xz -C "$work"
cd "$work/ncurses-$ncurses_version"
# Static, so the app needs no ncurses dylib. Read the terminfo database that macOS ships.
# Use --enable-overwrite to install include/curses.h. Without it, the build uses the old curses.h of the macOS SDK.
./configure --prefix="$ncurses_prefix" --enable-widec --enable-overwrite --without-shared --with-normal \
    --without-debug --without-cxx-binding --without-progs --without-tests --without-manpages \
    --disable-db-install --with-terminfo-dirs=/usr/share/terminfo \
    --with-default-terminfo-dir=/usr/share/terminfo \
    CFLAGS="-O2 -arch arm64 -arch x86_64" >/dev/null
make -j"$(sysctl -n hw.ncpu)" >/dev/null
make install >/dev/null
# Link include/ncursesw to include, as Homebrew ncurses does. FindCurses looks for the wide headers there.
ln -sfn . "$ncurses_prefix/include/ncursesw"
lipo "$ncurses_prefix/lib/libncursesw.a" -verify_arch arm64 x86_64
