#!/usr/bin/env bash
# F-053 witness (against the current tree): the cross-check of tools/verify_run.py that compares the peer's own resident-size series (read from /proc/self/statm)
# with the collectors' peak (VmHWM of /proc/<pid>/status) is run on the committed example run with the numbers of a run the owner's quick pass rejected
# (series maximum 24522752 bytes, collectors' peak 23883776: 2.7 % apart, 156 pages), and with a peak that is really too low (8 MiB: the check must
# still fail). Takes a second; reads the repository only.
# The kernel's side of the finding (the two files do not agree for one process at one moment) is `tools/witnesses/F-053/probe.py`, whose numbers vary by host.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'PY'
import copy, json, os, sys
root = sys.argv[1]
sys.path[:0] = [os.path.join(root, "tools"), os.path.join(root, "tests")]
import verify_run
rec = json.load(open(os.path.join(root, "tools", "collect", "example", "run.json")))
peer = rec["peers"][0]


def errors(seen, peak):
    p = copy.deepcopy(peer)
    series = p["verdicts"]["evidence"]["series"]
    for x in series:
        x["rss_bytes"] = min(x["rss_bytes"], peak)
    series[len(series) // 2]["rss_bytes"] = seen
    p["collectors"]["process"]["rss_peak_bytes"] = peak
    return [e for e in verify_run.cross_check(p["verdicts"], p["summary"], p["collectors"]) if "resident" in e]


for label, seen, peak in (("the owner's rejected run (series 24522752, peak 23883776)", 24522752, 23883776),
                          ("a peak that is far too low (series 24522752, peak 8388608)", 24522752, 8388608)):
    e = errors(seen, peak)
    print("%s: %s" % (label, e[0] if e else "accepted"))
PY
