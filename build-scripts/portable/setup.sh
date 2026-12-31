#!/usr/bin/env bash
# Run from the repository root on Linux. Keep the two sysroots separate from host dependencies.
set -euo pipefail
sums=$PWD/build-scripts/portable/SHA256SUMS
mkdir -p out/portable
cd out/portable

fetch() {
    local file=$1 url=$2 hash
    hash=$(awk -v file="$file" '$2 == file {print $1}' "$sums")
    [[ $hash =~ ^[a-f0-9]{64}$ ]]
    if [[ ! -f $file ]]; then
        curl --retry 3 -fsSL "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    echo "$hash  $file" | sha256sum --check
}

if [[ $1 == macos ]]; then
    sdk=MacOSX26.5-open-sdk-232a9d8.tar.xz
    fetch "$sdk" "https://github.com/tpoechtrager/osxcross-open-sdk/releases/download/232a9d8/$sdk"
    tar xf "$sdk"
    mkdir -p frameworks
elif [[ $1 == windows ]]; then
    mingw=llvm-mingw-20261202-ucrt-ubuntu-22.04-x86_64
    fetch "$mingw.tar.xz" "https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/$mingw.tar.xz"
    tar xf "$mingw.tar.xz"
    fetch sqlite.zip https://sqlite.org/2025/sqlite-amalgamation-3500400.zip
    fetch zlib.tar.gz https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
    unzip -oq sqlite.zip
    tar xf zlib.tar.gz
    mkdir -p win/{lib,include}
    tool=$PWD/$mingw/bin/x86_64-w64-mingw32
    "$tool-clang" -O1 -c sqlite-amalgamation-3500400/sqlite3.c -o sqlite.o
    "$tool-ar" rcs win/lib/libsqlite3.a sqlite.o
    cp sqlite-amalgamation-3500400/sqlite3.h win/include/
    (
        cd zlib-1.3.1
        "$tool-clang" -O1 -c adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
            infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c
        "$tool-ar" rcs ../win/lib/libz.a ./*.o
        cp zlib.h zconf.h ../win/include/
    )
else
    exit 2
fi

# Match the official frameworks in macos-universal-libs.sh.
for spec in SDL:SDL3:3.4.8 SDL_image:SDL3_image:3.4.4 SDL_ttf:SDL3_ttf:3.2.2 SDL_mixer:SDL3_mixer:3.2.0; do
    IFS=: read -r repo name version <<<"$spec"
    base="https://github.com/libsdl-org/$repo/releases/download/release-$version"
    if [[ $1 == macos ]]; then
        fetch "$name.dmg" "$base/$name-$version.dmg"
        7z x -y -omac "$name.dmg" '*macos-arm64_x86_64*' -r >/dev/null
        cp -a "mac/$name/$name.xcframework/macos-arm64_x86_64/$name.framework" frameworks/
        test -f "frameworks/$name.framework/$name"
    else
        fetch "$name.tar.gz" "$base/$name-devel-$version-mingw.tar.gz"
        tar xf "$name.tar.gz" --wildcards --strip-components=2 -C win '*/x86_64-w64-mingw32/*'
    fi
done
if [[ $1 == macos ]]; then
    sed -i 's/_sdl_ttf_framework_path/_sdl3_ttf_framework_path/' \
        frameworks/SDL3_ttf.framework/Versions/A/Resources/CMake/SDL3_ttfConfig.cmake
fi
