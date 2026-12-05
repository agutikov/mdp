#!/usr/bin/env bash
# F-057 witness (against the current tree): the quick point of a sweep entry is the middle value it selects, taken without asking whether that point can give a record in the quick window
# (1 s of load, 0.5 s warm-up, the processes ended by themselves). Three entries of the manifest have a middle point that cannot: `reqresp_outage` (outage 2 s: every datagram of the requester is
# dropped for the 2 s, so no request completes in a window of 1 s and the record has no rate), `topology_iops-baselines` (raw UDP from 4 senders into one receiver, F-040: the receiver
# waits for an end marker the kernel dropped, the run fails at its limit) and `peers_iops-udp_mmsg` (2 senders: 4 of 5 complete, F-040). Prints the quick tokens of each entry.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'PY'
import os, sys
root = sys.argv[1]
sys.path[:0] = [os.path.join(root, "tools", "bench")]
from lib import suite_manifest as sm, runner
m = sm.load()
print("quick window %g s, warm-up %g s" % (runner.QUICK["duration_s"], runner.QUICK["warmup_s"]))
for ident in ("reqresp_outage", "topology_iops-baselines", "peers_iops-udp_mmsg"):
    item = m.item(ident)
    for entry in item["runs"]:
        print("%-24s quick: %s" % (ident, " ".join(sm.quick_only(entry))))
PY
