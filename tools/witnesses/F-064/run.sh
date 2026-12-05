#!/usr/bin/env bash
# F-064 witness (against the current tree): after a start() that threw (a thread could not be pinned), a second start()
# returns normally although the context is dead: the stop flag of the failed attempt is still set, the new threads exit
# at once, send() answers `stopped` and failed() is false. Builds driver.cc against the library of BUILD (default
# build/, which must be built); takes about 3 s.
# Fixed: expected.txt records the behaviour with the fix.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
build=${BUILD:-$root/build}
d=$(mktemp -d /tmp/f064.XXXXXX)
trap 'rm -rf "$d"' EXIT
${CXX:-c++} -std=c++23 -O2 -DSPDLOG_SHARED_LIB -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -pthread -rdynamic -I"$root/include" \
    "$root/tools/witnesses/F-064/driver.cc" -o "$d/driver" -Wl,-rpath,"$build/src/mdp" "$build/src/mdp/libmdp.so" -lspdlog -lfmt
timeout 60 "$d/driver" || true
