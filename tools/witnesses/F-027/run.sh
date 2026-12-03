#!/usr/bin/env bash
# F-027 witness (against the current tree): one run of the committed sweep msgsize_bulk, the library at 4 MiB messages (full
# duration of the sweep, 20 s after a warm-up of 4 s), taken by the runner; the sender's verdict `bounded_memory` fails: its
# resident memory grows by gigabytes over the last third of the run. The same point at 1 MiB passes (`VALUE=1MiB`). The numbers
# depend on the host; the status does not. Takes about half a minute. VALUE and VARIANT override the point.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f027.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" msgsize_bulk --runs-dir "$d" --only "variant=${VARIANT:-unoptimized}" --only "value=${VALUE:-4MiB}" --only repeat=1 >/dev/null 2>&1 || true
python3 - "$d" <<'P' | sed -E 's/[0-9]+\.[0-9]+ MiB/N MiB/g; s/\([0-9]+ samples, [0-9]+ messages\)/(N samples, N messages)/'
import glob, json, sys
for f in sorted(glob.glob(sys.argv[1] + "/msgsize_bulk/*/req.verdicts.json")):
    v = json.load(open(f))["verdicts"]["bounded_memory"]
    print("sender bounded_memory: %s: %s" % (v["status"], v["detail"]))
P
