#!/usr/bin/env bash
# Builds the counting `operator new` (tests/collect/count_allocs_preload.cc) that the profile jobs preload to count allocations, and prints the path of the library.
# The directory is build/alloc, configured here with -Dcount_allocs=true when it does not exist (the same way tools/bench_build.sh sets up its directories);
# ALLOC_BUILD_DIR names another directory (the gate's test builds one in a scratch folder). BUILDTYPE (default release) is the Meson build type.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
bd=${ALLOC_BUILD_DIR:-$root/build/alloc}
bt=${BUILDTYPE:-release}
[ -f "$bd/build.ninja" ] || meson setup "$bd" "$root" --buildtype="$bt" -Dcount_allocs=true >&2
ninja -C "$bd" tests/libmdp_count_allocs.so >&2
echo "$bd/tests/libmdp_count_allocs.so"
