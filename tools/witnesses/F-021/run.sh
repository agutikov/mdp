#!/usr/bin/env bash
# F-021 witness (against the current build): a one-way flood of 64 B messages for 4 s between two mdp_peer processes on the
# loopback makes the receiver's resident memory pass the bound of its bounded_memory verdict, which fails. For 1 s it passes.
# The unoptimized rows of every one-way sweep (iops class) of the benchmark runner are left out of the report for that
# reason. PEER overrides the mdp_peer path; the output is the verdict for each duration.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/bench-release/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f021.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$d"' EXIT
for dur in 1s 4s; do
    port=$((21000 + RANDOM % 3000))
    "$peer" --listen 127.0.0.1:$port --quiet --log-level error --pattern uni --expect-sources 1 --json "$d/r.json" --verdicts "$d/r.v.json" >/dev/null 2>&1 &
    sleep 0.3
    "$peer" --listen 127.0.0.1:$((port + 1)) --quiet --log-level error --pattern uni --size 64 --duration "$dur" --seed 1 \
        --dest 127.0.0.1:$port --json "$d/s.json" --verdicts "$d/s.v.json" >/dev/null 2>&1
    wait
    python3 - "$d/r.v.json" "$dur" <<'P'
import json, sys
v = json.load(open(sys.argv[1]))["verdicts"]["bounded_memory"]
print("%s: bounded_memory %s" % (sys.argv[2], v["status"]))
P
done
