#!/usr/bin/env bash
# F-038 witness (against the current tree): one repeat of the committed sweep reqresp_offered_load at overload (150 % of the calibrated
# rate), the library and the framed TCP baseline. Both sources fall behind their schedule (the achieved rate is below the offered one);
# the library's record carries the corrected round trip (from the intended send time) and the schedule lag, the baseline's carries neither
# (counts of zero, lag zero): its latency is the round trip from the actual send, which a saturated sender does not make longer.
# Takes about a minute. The runs go to a scratch directory that is removed.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f038.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" reqresp_offered_load --runs-dir "$d" --only variant=unoptimized,tcp_framed --only value=overload --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" <<'P'
import glob, json, sys
for variant in ("unoptimized", "tcp_framed"):
    for f in glob.glob("%s/reqresp_offered_load/%s.*/run.json" % (sys.argv[1], variant)):
        r = json.load(open(f))
        req = [p["summary"] for p in r["peers"] if p["name"] == "req"][0]
        offered = r["bench"]["reference_messages_per_s"] * 1.5
        print("%s: achieved below offered: %s; corrected round trips recorded: %s; schedule lag recorded: %s" % (
            variant, "yes" if req["msgs_per_s"] < 0.9 * offered else "no", "yes" if req["rtt_intended_count"] > 0 else "no",
            "yes" if req["schedule_lag_max_us"] > 0 else "no"))
P
