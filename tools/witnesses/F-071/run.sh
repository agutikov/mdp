#!/usr/bin/env bash
# F-071 witness (against the current tree): a retransmission is counted when it becomes due, not when its datagram
# goes out, so with fewer datagrams in a round than are due a message is given up after fewer retransmissions than
# retransmission_retry_limit, or none. Builds driver.cc against the library of BUILD (default build/, which must be
# built). The clock of the driver is made up: the output is the same in every run.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f071.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    -I"$root/src/mdp" "$root/tools/witnesses/F-071/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" \
    "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver"
