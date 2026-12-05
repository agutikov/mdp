#!/usr/bin/env bash
# F-072 witness (the evidence of one run; the run itself is not reproduced on demand): evidence.json.gz is the receiver's verdict
# document of a one-way 1 KiB run that failed bounded_memory. `mdp_peer --evaluate` judges the evidence again; then the resident
# size and the confirmation entries at points of the last third of the run: a step late in the run, flat after it.
# PEER overrides the mdp_peer path (default build/, which must be built).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
peer=${PEER:-$here/../../../build/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f072.XXXXXX)
trap 'rm -rf "$d"' EXIT
gzip -dc "$here/evidence.json.gz" >"$d/v.json"
"$peer" --evaluate "$d/v.json" >"$d/again.json" || [ $? -eq 1 ]
python3 - "$d/v.json" "$d/again.json" <<'P'
import json, sys
series = json.load(open(sys.argv[1]))["evidence"]["series"]
v = json.load(open(sys.argv[2]))["verdicts"]["bounded_memory"]
print("bounded_memory %s: %s" % (v["status"], v["detail"]))
print("messages received | resident MiB | confirmation entries | delivery queue")
n = len(series)
for i in [n - 1 - k * (n // 3) // 8 for k in range(8, -1, -1)]:
    s = series[i]
    print("%d | %.1f | %d | %d" % (s["progress"], s["rss_bytes"] / 2**20, s["pending_confirmations"], s["delivery_queue_length"]))
P
