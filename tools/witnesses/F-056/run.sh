#!/usr/bin/env bash
# F-056 witness (against the current tree): the time a profile job gives its processes to end after the load stopped (`duration + grace`) against the time the peers give themselves to drain
# (`--drain-timeout`, 30 s by default). When the drain of a sender runs to its own timeout the peer ends by itself, a little after `duration + 30 s`, and the job has already declared
# the run stuck at `duration + grace`: `timeout after 36.5 s ... still running`. Read from the sources; nothing is started.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'PY'
import os, re, sys
root = sys.argv[1]
sys.path[:0] = [os.path.join(root, "tools", "bench"), os.path.join(root, "tools", "profile")]
import profile as pf
drain = int(re.search(r"drain_timeout_ns = ([\d']+);", open(os.path.join(root, "src/peer/options.h")).read()).group(1).replace("'", "")) / 1e9
grace = getattr(pf, "GRACE_S", None)
if grace is None:
    grace = int(re.search(r"_grace=(\d+)", open(os.path.join(root, "tools/profile/profile.py")).read()).group(1))
print("peer drain timeout %g s; profile job grace %g s: %s" % (drain, grace, "the job gives up before a peer that drains to its timeout can end" if grace <= drain + 5 else "the job waits for the peer's own timeout"))
PY
