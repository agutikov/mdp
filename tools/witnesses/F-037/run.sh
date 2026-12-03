#!/usr/bin/env bash
# F-037 witness (against the current tree): one repeat of two points of the committed sweep offered_load_iops, the library's one-way 1 KiB
# messages offered 100 % and 150 % (overload) of the closed-loop rate the runner calibrates. Printed: whether the goodput at overload is
# below three quarters of the goodput at 100 %, whether the generator's retries of a full send queue are over ten million in the run, and whether over
# a tenth of the data datagrams were sent again. The numbers depend on the host, the lines do not. Takes about two minutes. The runs go to a
# scratch directory that is removed.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f037.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" offered_load_iops --runs-dir "$d" --only variant=unoptimized --only value=100,overload --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" <<'P'
import glob, json, sys
got = {}
for f in glob.glob(sys.argv[1] + "/offered_load_iops/unoptimized.*/run.json"):
    r = json.load(open(f))
    req = [p["summary"] for p in r["peers"] if p["name"] == "req"][0]
    c = req["stats"]["counters"]
    got[r["bench"]["value"]] = (req["msgs_per_s"], req["send_queue_full_retries"], c["retransmissions_data"] / c["tx_data_packets"])
full, over = got[100.0], got["overload"]
print("goodput at overload under three quarters of the goodput at 100 %%: %s" % ("yes" if over[0] < 0.75 * full[0] else "no"))
print("retries of a full send queue over ten million at overload: %s" % ("yes" if over[1] > 1e7 else "no"))
print("over a tenth of the data datagrams sent again at overload: %s (at 100 %%: %s)" % ("yes" if over[2] > 0.1 else "no", "yes" if full[2] > 0.1 else "no"))
P
