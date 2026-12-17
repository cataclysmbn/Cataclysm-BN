#!/usr/bin/env bash
# Remove tiles-only files, loading screens and soundpacks from a tiles package to make a curses package.
# Usage: remove-tiles-files.sh <package-root>
# package-root is the install prefix on Linux and Cataclysm.app/Contents/Resources on macOS.
set -euo pipefail
cd "$1"
# The loading screen paths match .gitignore.
rm -rf cataclysm-bn-tiles gfx lib/libSDL3_image* lib/libSDL3_ttf* SDL3_image.framework SDL3_ttf.framework \
    data/json/loading data/mods/*/loading data/mods/gunchair/scarf_gunchair.png
find data/sound -mindepth 1 -maxdepth 1 ! -name Basic -exec rm -r {} +
