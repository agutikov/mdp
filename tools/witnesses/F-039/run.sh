#!/usr/bin/env bash
# F-039 witness (against the current tree): the two baselines refuse a second destination, so the 1:N and N:N rows of the topology sweeps
# (one requester calling several responders, a mesh of requesters and responders) have no baseline. Nothing is sent: the programs
# exit at the argument check. Needs the benchmark build (tools/bench_build.sh); MDP_BENCH_DIR names another build's tools/bench.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
bin="${MDP_BENCH_DIR:-$root/build/bench-release/tools/bench}"
for b in tcp_framed udp_mmsg; do
    out=$("$bin/$b" --pattern reqresp --duration 1s --dest 127.0.0.1:1 --dest 127.0.0.1:2 2>&1); rc=$?
    echo "$b: exit status $rc: $out"
done
