#!/usr/bin/env python3
"""F-053: over the run records under the folders given (any depth, `run.json` with the peers' verdict files next to it), how far the peer's resident-size series
(max of rss_bytes, /proc/self/statm) is above the collectors' peak (VmHWM): runs with a positive difference, the largest, and the runs the 2 % + one page rule rejects.
Read-only. python3 tools/witnesses/F-053/survey.py runs/suite-*/"""
import json
import os
import sys

rows = []
for top in sys.argv[1:]:
    for dp, _, fn in os.walk(top):
        if "run.json" not in fn:
            continue
        try:
            rec = json.load(open(os.path.join(dp, "run.json")))
        except (OSError, ValueError):
            continue
        for peer in rec["peers"]:
            proc = (peer.get("collectors") or {}).get("process") or {}
            try:
                ev = json.load(open(os.path.join(dp, peer["name"] + ".verdicts.json")))["evidence"]
            except (OSError, ValueError, KeyError):
                continue
            if proc.get("available") and ev["rss_available"] and ev["series"]:
                seen, peak = max(x["rss_bytes"] for x in ev["series"]), proc["rss_peak_bytes"]
                rows.append((seen - peak, seen, peak, dp))
rows.sort()
print("%d peers with both readings; series above the collectors' peak in %d; largest excess %d bytes (%d pages); rejected by 2%% + 4096: %d" % (
    len(rows), sum(1 for r in rows if r[0] > 0), rows[-1][0] if rows else 0, (rows[-1][0] // 4096) if rows else 0,
    sum(1 for r in rows if r[1] > r[2] * 1.02 + 4096)))
