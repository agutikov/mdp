#!/usr/bin/env bash
# F-058 witness (against the current tree): a run in which the load made no progress in the measured window (an outage longer than the window: every request of the window is still open at
# its end) has a record that is whole, with a rate of 0, and the report calls it damaged (`no load source with a rate in the record`): the run is in no table and `report.py` ends with
# status 1. The record is the committed example run with the rate of its load source set to 0.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'PY'
import copy, json, os, sys
root = sys.argv[1]
sys.path[:0] = [os.path.join(root, "tools", "bench")]
from lib import aggregate
rec = json.load(open(os.path.join(root, "tools", "collect", "example", "run.json")))
rec = copy.deepcopy(rec)
loads = [p for p in rec["peers"] if p["summary"]["role"] in aggregate.LOAD_ROLES]
for p in loads:
    p["summary"]["msgs_per_s"] = 0
    p["summary"]["payload_gbytes_per_s"] = 0
try:
    m = aggregate.run_metrics(rec, "reqresp")
    print("%d load source(s), rate 0: messages_per_s %s, rtt_p50_us %s" % (len(loads), m["messages_per_s"], m["rtt_p50_us"]))
except aggregate.Damaged as e:
    print("%d load source(s), rate 0: DAMAGED: %s" % (len(loads), e))
PY
