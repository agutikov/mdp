#!/usr/bin/env bash
# F-043 witness (against the current tree): one repeat of the committed sweep reqresp_hold_message at 10 s, 16 requests open: one request is held
# back (every transmission of it dropped by tools/udp_shim.py) for 10 s. The held request completes with the resend at 12.6 s, and the loop
# stops for seconds before that: the sender starts no message more than max_enqueued_packets (65 536) ids after the oldest unconfirmed one.
# Takes about 45 s. The run goes to a scratch directory that is removed. Needs the benchmark build (tools/bench_build.sh).
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f043.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" reqresp_hold_message --runs-dir "$d" --only value=10s --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" "$root" <<'P'
import glob, json, os, sys
sys.path.insert(0, os.path.join(sys.argv[2], "tools", "bench"))
import recovery
found = False
for run in glob.glob("%s/reqresp_hold_message/unoptimized.*" % sys.argv[1]):
    if not os.path.exists(run + "/run.json"):
        continue
    rec = json.load(open(run + "/run.json"))
    bench = json.load(open(run + "/bench.json"))
    f = recovery.figures(run, rec, bench)
    print("held for 10 s: the held request completed after more than 12 s: %s; the loop was quiet for more than 4 s: %s" % (
        "yes" if f["rtt"][3] > 12e6 else "no", "yes" if f["stall"] > 4000 else "no"))
    found = True
if not found:
    print("the run did not end: take it again")
P
