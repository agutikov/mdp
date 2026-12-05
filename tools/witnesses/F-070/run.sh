#!/usr/bin/env bash
# F-070 witness (against the current tree): between the removal of an idle peer and the call of on_peer_evicted the
# sender thread writes a log line; the driver holds that line, reads peer_count() until it is 0 and then the number of
# calls, as the test does. Builds driver.cc against the library of BUILD (default build/, which must be built).
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f070.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-070/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver"
