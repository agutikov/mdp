#!/usr/bin/env bash
# F-047 witness (against the current tree): the report is run over a runs folder that also holds the profile tool's own folder
# (`runs/profiles/<job>/`, where `tools/profile/profile.py run` writes by default). The report reads every folder of the runs directory as a
# sweep, so `profiles` is a sweep of damaged runs: the exit status is 1 and a page `profiles.md` (and csv files) is written beside the tables.
# The committed fixture runs stand for the sweeps; the profile folder holds what a profile job leaves (a summary.txt and a raw/ folder).
# Takes a few seconds. Everything goes to a scratch directory that is removed.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f047.XXXXXX)
trap 'rm -rf "$d"' EXIT
cp -r "$root/tests/bench/fixtures/runs" "$d/runs"
python3 "$root/tools/bench/report.py" "$d/runs" --out "$d/clean" --orientation >/dev/null 2>&1 && clean=yes || clean=no
mkdir -p "$d/runs/profiles/reqresp_open64/raw"
echo "profile reqresp_open64" > "$d/runs/profiles/reqresp_open64/summary.txt"
python3 "$root/tools/bench/report.py" "$d/runs" --out "$d/out" --orientation >/dev/null 2>&1 && rc=yes || rc=no
echo "report over the sweeps alone ends with status 0: $clean"
echo "report with a profile folder beside them ends with status 0: $rc"
echo "a page for the profile folder is written: $([ -e "$d/out/profiles.md" ] && echo yes || echo no)"
