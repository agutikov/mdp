#!/usr/bin/env python3
"""unfinished.py RUNS_DIR SWEEP...: per point, the runs that did not end, and what the load source's own record says of them.

A run that fails by the runner's timeout has no run record and no verdict: the report lists it as not run and its point has no number.
The load source (`req`) writes its summary before it exits, so it is read here, from `req.json` of each failed run and nothing else. The
figures are the sender's own counts, not a goodput (nothing was verified at the receiver, which never ended):

  failed / runs      failed runs over runs of the point (every run folder with a status)
  sent               messages the load source sent in the run (median over the failed runs)
  confirmed          messages the peer confirmed as received (the sender's count)
  outstanding        sent less confirmed less timed out, at the end of the sender's drain

    python3 tools/bench/unfinished.py runs loss_wide
"""
import glob
import json
import os
import statistics
import sys


def main(argv):
    if len(argv) < 3:
        print(__doc__.split("\n\n")[0], file=sys.stderr)
        return 2
    runs_dir = argv[1]
    for sweep in argv[2:]:
        pts = {}
        for d in sorted(glob.glob(os.path.join(runs_dir, sweep, "*", "status.json"))):
            folder = os.path.dirname(d)
            name = os.path.basename(folder)
            variant, _, rest = name.partition(".")
            value = rest.split(".r")[0]
            key = (value, variant)
            p = pts.setdefault(key, {"runs": 0, "failed": []})
            p["runs"] += 1
            if json.load(open(d)).get("state") == "failed":
                try:
                    s = json.load(open(os.path.join(folder, "req.json")))
                except (OSError, ValueError):
                    continue
                p["failed"].append((s["tx_messages"], s["tx_confirmed"], s["tx_messages"] - s["tx_confirmed"] - s["tx_timed_out"]))
        print("### `%s`\n" % sweep)
        print("| point | failed / runs | sent | confirmed | outstanding |\n| --- | --- | --- | --- | --- |")
        for key in sorted(pts, key=lambda k: (float(k[0].split("=")[-1]) if k[0].split("=")[-1].replace(".", "").isdigit() else 0, k[1])):
            p = pts[key]
            if not p["failed"]:
                continue
            f = p["failed"]
            print("| %s | %d / %d | %d | %d | %d |" % (key[0], len(f), p["runs"], statistics.median(x[0] for x in f),
                                                      statistics.median(x[1] for x in f), statistics.median(x[2] for x in f)))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
