#!/usr/bin/env bash
# F-044 witness (against the current tree): one repeat of the committed sweep reqresp_outage at 2 s, 64 requests open: everything the requester
# sends is dropped for the first 2 s. The path is back at 2 s and the loop moves again only at 3.0 s, with the resend of the retransmission timer
# (200 ms doubling: 200, 600, 1400, 3000 ms). Takes about 30 s. The run goes to a scratch directory that is removed. Needs the benchmark build.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f044.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" reqresp_outage --runs-dir "$d" --only value=2s --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" "$root" <<'P'
import glob, json, os, sys
sys.path.insert(0, os.path.join(sys.argv[2], "tools", "bench"))
import recovery
found = False
for run in glob.glob("%s/reqresp_outage/unoptimized.*" % sys.argv[1]):
    if not os.path.exists(run + "/run.json"):
        continue
    f = recovery.figures(run, json.load(open(run + "/run.json")), json.load(open(run + "/bench.json")))
    end = f["stall_end"]
    print("outage of 2 s: first response after the outage between 2.9 s and 3.2 s: %s; no response in the second after the path was back: %s" % (
        "yes" if end is not None and 2900 <= end <= 3200 else "no (%s)" % end, "yes" if f["stall"] > 2900 else "no"))
    found = True
if not found:
    print("the run did not end: take it again")
P
