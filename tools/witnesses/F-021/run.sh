#!/usr/bin/env bash
# F-021 witness (against the current build): a one-way flood of 64 B messages between two mdp_peer processes on the
# loopback; the output is the receiver's bounded_memory verdict for each duration. Before the fix the verdict failed from
# 4 s on (the confirmation entries of the library, which follow the rate of the sender, were not explained by their gauge);
# it now passes at every duration. PEER overrides the mdp_peer path.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/bench-release/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f021.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$d"' EXIT
for dur in 1s 4s 8s; do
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
