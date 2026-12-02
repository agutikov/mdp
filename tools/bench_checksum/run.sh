#!/bin/sh
# Builds and runs the checksum microbenchmark at release flags (-O2, no
# -march: the hardware CRC is chosen at run time, as in the library).
# usage: tools/bench_checksum/run.sh [cpu]    (default cpu 2; output also in the build dir)
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${BENCH_OUT:-$root/build/bench_checksum}
mkdir -p "$out"
xx=""
if echo '#include <xxhash.h>' | ${CXX:-c++} -x c++ -E - >/dev/null 2>&1; then
    xx="-DHAVE_XXHASH -lxxhash"
fi
${CXX:-c++} -std=c++23 -O2 -DNDEBUG -I"$root/include" -I"$root/src/mdp" $xx \
    "$root/tools/bench_checksum/bench_checksum.cc" "$root/src/mdp/wire.cc" -o "$out/bench_checksum" -lspdlog -lfmt -pthread
"$out/bench_checksum" "${1:-2}" | tee "$out/result.txt"
