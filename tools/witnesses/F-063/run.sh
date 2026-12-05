#!/usr/bin/env bash
# F-063 witness (against the current tree): blacklist(address, false) of an address that is not IPv4 makes a peer that
# the sender thread sends to on the IPv4 socket; the failed sendmmsg() stops the whole instance (error send_failed).
# Builds driver.cc against the library of BUILD (default build/, which must be built); takes about 5 s.
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f063.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-063/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver" || true
