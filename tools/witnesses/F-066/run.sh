#!/usr/bin/env bash
# F-066 witness (against the current tree): delivered_repeats=4294967295, the largest value the key accepts, repeats the
# delivered confirmation never (the receiver compares with the limit plus one in 32 bits, which is 0). Builds driver.cc
# against the library of BUILD (default build/, which must be built); takes about 12 s.
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f066.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-066/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver" || true
