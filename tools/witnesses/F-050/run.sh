#!/usr/bin/env bash
# F-050 witness (against the current tree): the suite's report over the fixture data directory of tests/bench (make_suite_fixture.py) is checked with
# tools/check_links.py. `report.md` is the sections' pages one after the other, and the links the pages hold are written for `sections/<id>.md` (`../derived/x.md`,
# `../tables/x.md`); in `report.md`, one level up, they point outside the report. The pages of `sections/` themselves resolve.
# Takes a few seconds. Everything goes to a scratch directory that is removed.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f050.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 - "$root" "$d" <<'PY'
import os, sys
root, d = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tools", "bench"), os.path.join(root, "tests", "bench")]
import make_suite_fixture as fx
import suite
data = fx.build(os.path.join(d, "data"))
with open(os.devnull, "w") as null:
    sys.stdout = null
    rc = suite.main(["report", data, "--annotations", os.path.join(root, "tests", "bench", "fixtures", "suite_annotations")])
    sys.stdout = sys.__stdout__
sys.path.insert(0, os.path.join(root, "tools"))
import check_links
def broken(path):
    pages = [path] if os.path.isfile(path) else [os.path.join(path, f) for f in sorted(os.listdir(path))]
    return [(f, n, t) for f in pages for n, t in check_links.broken_links(f)]
rep = os.path.join(data, "report")
print("report written: %s" % ("yes" if rc == 0 else "no"))
print("every link of report/sections resolves: %s" % ("yes" if not broken(os.path.join(rep, "sections")) else "no"))
print("every link of report/report.md resolves: %s" % ("yes" if not broken(os.path.join(rep, "report.md")) else "no"))
PY
