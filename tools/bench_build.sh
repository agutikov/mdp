#!/usr/bin/env bash
# Builds this tree for benchmarks and prints the path of its mdp_peer.
# BUILDTYPE (default release) is the Meson build type; the build directory is
# build/bench-$BUILDTYPE. Every benchmark script takes its binaries from here
# (and the original's from `BUILDTYPE=... tools/build_original.sh`), so that
# both sides of a comparison have the same build type, and a benchmark never
# picks up whatever build/ was configured with. The repository default is
# release as well (O-034); the gate's sanitizer builds are debug.
# BENCH_CPP_ARGS adds compiler flags (e.g. "-g" for perf symbols; -g does not
# change the generated code) in its own directory build/bench-$BUILDTYPE-g.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
bt=${BUILDTYPE:-release}
bd="$root/build/bench-$bt"
args=()
if [ -n "${BENCH_CPP_ARGS:-}" ]; then
    bd="$bd-g"
    args=(-Dcpp_args="$BENCH_CPP_ARGS")
fi
[ -f "$bd/build.ninja" ] || meson setup "$bd" "$root" --buildtype="$bt" "${args[@]}" >&2
ninja -C "$bd" src/peer/mdp_peer >&2
echo "$bd/src/peer/mdp_peer"
