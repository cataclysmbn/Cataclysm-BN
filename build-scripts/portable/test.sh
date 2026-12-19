#!/usr/bin/env bash
# Run both suites on the build host. Keep the original build tree and its library paths.
set -euo pipefail
export LP_NUM_THREADS=2
result=0
for bin in build/tests/cata_test build/tests/cata_test-tiles; do
    env -u DISPLAY -u WAYLAND_DISPLAY xvfb-run -a build-scripts/run-linux-test-shards.ts \
        --mode file-tags --jobs 4 --non-slow-shards 16 --shard-group 1/1 "$bin" -- \
        --min-duration 20 --use-colour yes --rng-seed time --error-format=github-action \
        --gpu-backend=software || result=1
done
build-scripts/get_all_mods.py build-scripts/mod_test_blacklist | while read -r mods; do
    build/tests/cata_test '~*' --user-dir=all_modded --mods="$mods"
done
exit "$result"
