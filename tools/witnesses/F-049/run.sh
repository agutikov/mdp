#!/usr/bin/env bash
# F-049 witness (against the current tree): a suite run kept in results/ (a folder of results/suite/, what the owner commits after a full run) is read by
# the inventory check of the gate (tools/bench/suite_inventory.py --check) as files of the manual baseline's report: every file has "no producer".
# The committed results/ is copied to a scratch directory and the files of a made-up suite run are added; nothing in the repository changes.
# Takes a few seconds.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f049.XXXXXX)
trap 'rm -rf "$d"' EXIT
cp -r "$root/results" "$d/results"
python3 - "$root" "$d/results" <<'PY'
import os, sys
root, results = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tools", "bench"), os.path.join(root, "tools", "bench", "lib")]
import suite_inventory as inv, suite_manifest as sm
m = sm.load()
def about_suite():
    return [p for p in inv.check_all(m, results=results) if p.startswith("results/suite")]
print("the inventory finds nothing to say about results/ alone: %s" % ("yes" if not about_suite() else "no"))
run = os.path.join(results, "suite", "unoptimized-0123456789ab-1")
os.makedirs(os.path.join(run, "report", "tables"))
for rel in ("suite.json", "report/report.md", "report/tables/msgsize_iops.csv"):
    with open(os.path.join(run, rel), "w") as f:
        f.write("x\n")
print("with a suite run kept under results/suite the inventory finds nothing to say about it: %s" % ("yes" if not about_suite() else "no"))
PY
