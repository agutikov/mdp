#!/usr/bin/env bash
# F-041 witness (against the current tree): one repeat of the committed sweep peers_iops, the library, 32 senders of one-way 1 KiB messages
# to one receiver. The sources' rates are far from equal (jain index below 0.8), and the kernel drops a tenth or more of the datagrams on the
# sockets. The run may instead end failed (F-029) on a take: the witness then says so and the output differs from expected.txt; take it again.
# Takes about half a minute. The runs go to a scratch directory that is removed. Needs the benchmark build (tools/bench_build.sh).
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f041.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" peers_iops --runs-dir "$d" --only variant=unoptimized --only value=32 --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" <<'P'
import glob, json, sys
found = False
for f in glob.glob("%s/peers_iops/unoptimized.*/run.json" % sys.argv[1]):
    r = json.load(open(f))
    rates = [p["summary"]["msgs_per_s"] for p in r["peers"] if p["name"].startswith("req")]
    jain = sum(rates) ** 2 / (len(rates) * sum(x * x for x in rates))
    sent = sum(p["summary"]["tx_messages"] for p in r["peers"] if p["name"].startswith("req"))
    drops = sum((p.get("collectors") or {}).get("sockets", {}).get("drops", 0) for p in r["peers"])
    print("32 senders: sources: %d; jain index below 0.8: %s; kernel drops above a tenth of the messages sent: %s" % (
        len(rates), "yes" if jain < 0.8 else "no", "yes" if drops > 0.1 * sent else "no"))
    found = True
if not found:
    print("the run ended failed (F-029): take it again")
P
