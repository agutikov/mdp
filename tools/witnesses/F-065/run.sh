#!/usr/bin/env bash
# F-065 witness (against the current tree): retransmission_retry_limit=4294967295 is accepted, and the first peer record
# is never made: the loop that sums the waits (`k <= limit`, 32 bits) does not end, so connect() does not return. Builds
# driver.cc against the library of BUILD (default build/, which must be built); takes about 20 s.
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f065.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-065/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver" || true
