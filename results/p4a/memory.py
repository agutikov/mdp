#!/usr/bin/env python3
"""memory.py RUNS_DIR...: the verdict bounded_memory of the receiver of every one-way 1 KiB run under the takes folders, per build.

RUNS_DIR is a folder results/p4a/neutrality.py wrote (ref/, new/, aside/). Printed: one line per run with the status and the
verdict's own words, then per build the runs, the failures, and the smallest, median and largest growth over the last third."""
import glob
import json
import os
import re
import statistics
import sys


def main(argv):
    seen = {"ref": [], "new": []}
    print("| runs folder | build | run | set aside | bounded_memory | growth over the last third, MiB | rx messages |")
    print("| --- | --- | --- | --- | --- | --- | --- |")
    for base in argv:
        for aside, side in ((False, "ref"), (False, "new"), (True, "ref"), (True, "new")):
            pattern = os.path.join(base, *(["aside"] if aside else []), side, "msgsize_iops", "unoptimized.size=1024.*", "run.json")
            for path in sorted(glob.glob(pattern)):
                with open(path) as f:
                    record = json.load(f)
                peer = [p for p in record["peers"] if p["name"] == "resp"][0]
                verdict = peer["verdicts"]["verdicts"]["bounded_memory"]
                m = re.search(r"grows (-?[0-9.]+) MiB", verdict.get("detail", ""))
                growth = float(m.group(1)) if m else None
                seen[side].append((verdict["status"], growth))
                run = os.path.basename(os.path.dirname(path)).rsplit(".", 1)[0].rsplit(".", 1)[1]
                print("| %s | %s | %s | %s | %s | %s | %d |" % (os.path.basename(base.rstrip("/")), side, run, "yes" if aside else "no", verdict["status"], growth,
                                                      peer["summary"]["rx_verified"]))
    print()
    print("| build | runs | failed | growth smallest / median / largest, MiB |")
    print("| --- | --- | --- | --- |")
    for side, runs in seen.items():
        g = [x[1] for x in runs if x[1] is not None]
        print("| %s | %d | %d | %.2f / %.2f / %.2f |" % (side, len(runs), sum(1 for x in runs if x[0] == "fail"), min(g), statistics.median(g), max(g)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
