#!/usr/bin/env bash
# F-036 witness (against the current tree): one repeat of one point of the committed sweep reqresp_fairness_overload, the framed TCP
# baseline with two requesters on one responder (16 requests open each, 4 KiB, offered 150 % of their calibrated rate). Every request is answered
# and every response arrives, but each requester sees only every second response number: the responder numbers its responses in ONE
# sequence for all connections, and each requester's verifier expects its own stream without a gap. The two verdicts that carry it are printed per
# process (before the fix: yes, yes, yes; after it: no, no, no) (other verdicts, such as the framed TCP's bounded_memory at overload, are not the witness's). Takes about a minute. The runs go to a scratch directory that is removed.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f036.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" reqresp_fairness_overload --runs-dir "$d" --only variant=tcp_framed --only value=2 --only repeat=1 >/dev/null 2>&1 || true
python3 -I - "$d" <<'P'
import glob, json, sys
folders = [f for f in glob.glob(sys.argv[1] + "/reqresp_fairness_overload/tcp_framed.*") if "_calibration" not in f]
for f in folders:
    for name in ("req1", "req2", "resp"):
        v = json.load(open("%s/%s.verdicts.json" % (f, name)))
        for check in ("unique_delivery", "loss_accounting"):
            if name.startswith("req") == (check == "unique_delivery"):
                print("%s %s failed: %s" % (name, check, "yes" if check in v["failed"] else "no"))
P
