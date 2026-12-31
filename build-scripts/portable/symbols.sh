#!/usr/bin/env bash
# Only strip staged files. Keep the original build tree usable by tests and debuggers.
set -euo pipefail
platform=${1:?expected linux, macos, windows or android}
input=${2:?expected a staged binary or APK}
output=${3:?expected a symbol directory}
name=${input##*/}
mkdir -p "$output"

elf_id() {
    # A debug-only ELF has an empty interpreter segment. readelf warns about it on stderr.
    readelf -n "$1" 2>/dev/null | awk '/Build ID:/ {print $3}'
}

check_elf() {
    local id
    id=$(elf_id "$1")
    test -n "$id" && test "$id" = "$(elf_id "$2")" || {
        echo "ELF build ID mismatch for $1" >&2
        exit 1
    }
    if [[ $(readelf -SW "$2" 2>/dev/null) != *" .debug_line "* ]]; then
        echo "No line information in $2" >&2
        exit 1
    fi
    if [[ $(readelf -SW "$1") =~ \.debug_(info|line)[[:space:]] ]]; then
        echo "Debug information left in $1" >&2
        exit 1
    fi
    echo "$1 ELF build ID $id"
}

case $platform in
    linux)
        debug="$output/$name.debug"
        objcopy --only-keep-debug "$input" "$debug"
        strip --strip-unneeded "$input"
        objcopy --add-gnu-debuglink="$debug" "$input"
        check_elf "$input" "$debug"
        ;;
    windows)
        pdb="$output/${name%.exe}.pdb"
        llvm-strip --strip-all "$input"
        pe_id=$(llvm-readobj --coff-debug-directory "$input" | awk '/PDBGUID:|PDBAge:/ {print $2}' | sort)
        pdb_id=$(llvm-pdbutil dump -summary "$pdb" | awk '/GUID:|Age:/ {print $2}' | sort)
        [[ $pe_id == *"{"* && $pe_id == *$'\n'* ]]
        test "$pe_id" = "$pdb_id"
        llvm-pdbutil dump -l "$pdb" | rg 'line/addr entries = [1-9]' >/dev/null
        ;;
    macos)
        bundle="$output/$name.dSYM"
        dsymutil "$input" -o "$bundle"
        if [[ $(uname) == Darwin ]]; then
            strip -S -x "$input"
            codesign --force --sign - "$input"
            dwarf=dwarfdump
        else
            llvm-strip -S -x "$input"
            dwarf=llvm-dwarfdump
        fi
        # A universal binary has one UUID per architecture.
        ids=$("$dwarf" --uuid "$input" | awk '{print $2, $3}' | sort)
        test -n "$ids"
        test "$ids" = "$("$dwarf" --uuid "$bundle" | awk '{print $2, $3}' | sort)"
        "$dwarf" --debug-line "$bundle" | awk '/name:.*\.(cpp|c)"/ {found=1} END {exit !found}'
        ;;
    android)
        symbols=${4:?expected the Gradle native debug symbols ZIP}
        tmp=$(mktemp -d)
        trap 'rm -f "$tmp/libmain.so" "$tmp/libmain.so.debug" && rmdir "$tmp"' EXIT
        unzip -p "$input" lib/arm64-v8a/libmain.so >"$tmp/libmain.so"
        # Check the packaged library after Gradle strips it.
        exports=$(readelf --dyn-syms --wide "$tmp/libmain.so" |
            awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") {print $8}' | LC_ALL=C sort)
        if [[ $exports != $'Java_org_libsdl_app_SDLActivity_onNativeVisibleDisplayFrameChanged\nSDL_main' ]]; then
            echo "Unexpected libmain.so exports. Check the SDL and JNI entry points." >&2
            exit 1
        fi
        unzip -p "$symbols" 'arm64-v8a/libmain.so*' >"$tmp/libmain.so.debug"
        check_elf "$tmp/libmain.so" "$tmp/libmain.so.debug"
        cp "$symbols" "$output/native-debug-symbols.zip"
        ;;
    *) exit 2 ;;
esac
