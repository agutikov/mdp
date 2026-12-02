#!/bin/sh
# Builds and runs the timing microbenchmark at release flags (-O2).
# usage: tools/bench_timing/run.sh [cpu]    (default cpu 2; output also in the build dir)
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${BENCH_OUT:-$root/build/bench_timing}
mkdir -p "$out"
${CXX:-c++} -std=c++23 -O2 -DNDEBUG -I"$root/include" -I"$root/src/mdp" \
    "$root/tools/bench_timing/bench_timing.cc" "$root/src/mdp/timing.cc" -o "$out/bench_timing" -pthread
"$out/bench_timing" "${1:-2}" | tee "$out/result.txt"
