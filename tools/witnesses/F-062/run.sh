#!/usr/bin/env bash
# F-062 witness (against the current tree): send() can accept a message for a peer that the sender thread evicts while
# send() copies the payload; the message gets an id and is never sent, ends in no event and has no state. A race: the
# driver tries up to 60 moments (usually the first few show it; each attempt takes about 1.5 s and a failed one 6 s more)
# with a message of 535 MB (the largest of block_size 8192; the driver needs about 1.1 GiB). Builds driver.cc against the
# library of BUILD (default build/, which must be built).
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f062.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -I"$root/include" \
    "$root/tools/witnesses/F-062/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 600 "$d/driver" || true
