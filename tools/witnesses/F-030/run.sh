#!/usr/bin/env bash
# F-030 witness (against the current tree): the five repeats of one point of the committed sweep tcp_buffer_iops (`tcp_framed`,
# one-way 1 KiB messages, read buffer 512 B; full duration of the sweep) taken by the runner, and the same for the 4 KiB read
# buffer. The rate of the 512 B point is in two clusters (about 0.5 and about 1.1 million messages a second) that the 4 KiB point
# does not show; the verdicts hold in all of them. The numbers and which repeats are fast depend on the host and the run; the
# line printed is the ratio of the largest to the smallest rate of each point (above 2 is "two clusters"). Takes about two minutes.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f030.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" tcp_buffer_iops --runs-dir "$d" --only variant=tcp_framed --only value=512B,4KiB >/dev/null 2>&1 || true
python3 - "$d" <<'P'
import glob, json, sys
rates = {}
for f in sorted(glob.glob(sys.argv[1] + "/tcp_buffer_iops/*/resp.json")):
    j = json.load(open(f))
    rates.setdefault(j["library_config"].split(";")[1], []).append(j["msgs_per_s"])
for buf in ("bufsize=512", "bufsize=4096"):
    r = rates.get(buf, [])
    print("%s: %d repeats, largest / smallest rate %s" % (buf, len(r), "above 2" if r and max(r) > 2 * min(r) else "at most 2"))
P
