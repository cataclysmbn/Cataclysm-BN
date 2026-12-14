#!/usr/bin/env bash
# Build the Linux tiles and curses packages in the same workspace.
set -euo pipefail
cmake --preset ci -DCATA_FORMAT_TARGETS=OFF -DUSE_PREFIX_DATA_DIR=OFF -DRELEASE=ON \
    -DTESTS=ON -DLUA_DOCS_ON_BUILD=OFF -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
    -DCMAKE_JOB_POOLS=link=1 -DCMAKE_JOB_POOL_LINK=link
targets=(cataclysm-bn-tiles cataclysm-bn translations cata_test cata_test-tiles)
cmake --build build --parallel 4 --target "${targets[@]}"
mkdir -p out/artifacts lang/mo
cmake --install build --prefix out/linux >/dev/null
for exe in out/linux/cataclysm-bn out/linux/cataclysm-bn-tiles; do
    bash build-scripts/portable/symbols.sh linux "$exe" out/symbols/linux
    env -u DISPLAY -u WAYLAND_DISPLAY "$exe" --version
done
tar czf out/artifacts/linux-x64.tar.gz -C out linux
