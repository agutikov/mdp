#!/usr/bin/env bash
# F-061 witness (against the current tree): config::on_error is called by the receiver thread while it holds the peer's
# mutex when the failure is confirmations_overflow, so a callback that calls stats_snapshot() never returns. Builds
# driver.cc against the library of BUILD (default build/, which must be built); takes about 5 s.
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f061.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-061/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver" || true
