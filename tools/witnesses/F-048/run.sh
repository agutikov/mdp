#!/usr/bin/env bash
# F-048 witness (against the current tree): the framed TCP baseline's responder with two requesters (300 requests of 4 KiB each, 8 open) writes a
# statistics series; its counter `messages_timed_out` is one number that must never go down. The responder sums what each requester reports
# about its responses, so after the first report the other requester's responses still count as unconfirmed (a jump), and the second report takes the
# number back down. A fast build samples between the two reports rarely; the ThreadSanitizer build (slower) does it on every run, so the witness runs
# that binary (build/tsan, made by the gate; the first argument may name another tcp_framed). Takes a few seconds.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
exe=${1:-$root/build/tsan/tools/bench/tcp_framed}
d=$(mktemp -d /tmp/f048.XXXXXX)
trap 'rm -rf "$d"; kill $(jobs -p) 2>/dev/null || true' EXIT
common=(--pattern reqresp --profile iops --size 4KiB --count 300 --outstanding 8)
base=(--drain-timeout 20s --linger 150ms --listen 127.0.0.1:0)
"$exe" --csv "$d/r.csv" --json "$d/r.json" --verdicts "$d/r.v.json" "${base[@]}" --expect-sources 2 "${common[@]}" >"$d/r.out" 2>&1 &
port=
for _ in $(seq 100); do
    port=$(sed -n 's/.*listening on [^ ]*:\([0-9]*\).*/\1/p' "$d/r.out" | head -1)
    [ -n "$port" ] && break
    sleep 0.1
done
for i in 1 2; do
    "$exe" --csv "$d/s$i.csv" --json "$d/s$i.json" --verdicts "$d/s$i.v.json" "${base[@]}" --dest "127.0.0.1:$port" "${common[@]}" >"$d/s$i.out" 2>&1 &
done
wait
python3 -I - "$d/r.csv" <<'P'
import csv, sys
rows = [r for r in csv.DictReader(open(sys.argv[1])) if r["scope"] == "instance"]
v = [int(r["messages_timed_out"]) for r in rows]
print("responder counter messages_timed_out never goes down: %s" % ("yes" if all(b >= a for a, b in zip(v, v[1:])) else "no"))
print("responder counter messages_timed_out ends at 0: %s" % ("yes" if v[-1] == 0 else "no"))
P
