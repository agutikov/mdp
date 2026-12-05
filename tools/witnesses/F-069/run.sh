#!/usr/bin/env bash
# F-069 witness (against the current tree): the receiver thread reads the clock for a confirmation before it takes the
# peer's mutex; the sender thread may send the message again in between, and the recovery episode that then ends at the
# earlier reading is shorter than the retransmission timeout. Whether the two threads meet so depends on the scheduler:
# the driver stops at the first such episode, at most after 20 s. Builds driver.cc against the library of BUILD
# (default build/, which must be built). Counts go to standard error.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f069.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-069/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver"
