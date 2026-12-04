#!/usr/bin/env bash
# F-042 witness (against the current tree): the responder is killed 4 s into a run and started again 1 s later on its port. One-way, the sender's
# loop resumes at once; in the request/response form the requester sends nothing after the restart (its 64 requests stay open: the responses of
# the new run are counted as duplicates and do not close them). Takes about 40 s (two runs of 14 s and their ends). Needs the benchmark build
# (tools/bench_build.sh); MDP_PEER names another mdp_peer. Scratch in a temporary folder that is removed.
set -uo pipefail
exec 2>/dev/null
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer="${MDP_PEER:-$root/build/bench-release/src/peer/mdp_peer}"
d=$(mktemp -d /tmp/f042.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$d"' EXIT
run() { # pattern
    local pat=$1 port=$((39100 + RANDOM % 400)) q=$((39600 + RANDOM % 400))
    local common=(--log-level error --quiet --block-size 4KiB --config 'checksum=off' --pattern "$pat")
    "$peer" --listen 127.0.0.1:$port --json "$d/$pat.resp.json" "${common[@]}" --expect-sources 1 & local r=$!
    sleep 0.5
    "$peer" --listen 127.0.0.1:$q --json "$d/$pat.req.json" --csv "$d/$pat.req.csv" "${common[@]}" --size 4096 --duration 14s --warmup 1s --seed 1 \
        --dest 127.0.0.1:$port --outstanding 64 & local s=$!
    sleep 4; kill -9 $r; wait $r 2>/dev/null; sleep 1
    "$peer" --listen 127.0.0.1:$port --json "$d/$pat.resp2.json" "${common[@]}" --expect-sources 1 & local r2=$!
    sleep 11; kill -TERM $s 2>/dev/null; sleep 1; kill -TERM $r2 2>/dev/null; sleep 1; kill -9 $s $r2 2>/dev/null
}
run uni 2>/dev/null
run reqresp 2>/dev/null
python3 -I - "$d" <<'P'
import csv, sys
d = sys.argv[1]
for pat, label in (("uni", "one-way"), ("reqresp", "request/response")):
    rows = [r for r in csv.DictReader(open("%s/%s.req.csv" % (d, pat))) if r["scope"] == "instance"]
    sent = {}
    prev = None
    for r in rows:
        t, m = int(r["t_ms"]), int(r["messages_sent"])
        if prev is not None and t >= 5500:   # after the new responder was started (5 s) and the first 0.5 s
            sent[0] = sent.get(0, 0) + m - prev
        prev = m
    n = sent.get(0, 0)
    print("%s: messages sent between 5.5 s and the end of the run: %s" % (label, "more than 100000" if n > 100000 else "fewer than 100" if n < 100 else "%d" % n))
P
