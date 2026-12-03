#!/usr/bin/env bash
# F-031 witness (against the current tree): one repeat of three points of the committed request/response sweeps, taken by the runner
# at its own spec (10 s of load): the raw UDP baseline `udp_mmsg` with 1024 requests open (MTU 1500 form), the same with 64 KiB
# requests (`reqresp_size`, 64 open), and the framed TCP baseline with 4096 open. Each prints the state of the run and the verdicts
# that failed. The raw UDP baseline has no retransmission and no flow control, so the kernel's socket buffers drop datagrams and
# its closed loop loses requests (a failed `unique_delivery`, `loss_accounting`; at 64 KiB the run does not end and the runner
# stops it after its grace); the framed TCP's resident memory is above the allowance of the verdict `bounded_memory`. The numbers
# depend on the host, the states do not. Takes about three minutes.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f031.XXXXXX)
trap 'rm -rf "$d"' EXIT
run() { python3 "$root/tools/bench/run.py" "$@" --runs-dir "$d" --only repeat=1 >/dev/null 2>&1 || true; }
run reqresp_outstanding_mtu1500 --only variant=udp_mmsg --only value=1024
run reqresp_size --only variant=udp_mmsg --only value=64KiB
run reqresp_outstanding_mtu1500 --only variant=tcp_framed --only value=4096
python3 -I - "$d" <<'P'
import glob, json, os, sys
for sweep in ("reqresp_outstanding_mtu1500", "reqresp_size"):
    for folder in sorted(glob.glob("%s/%s/*" % (sys.argv[1], sweep))):
        if not os.path.exists(folder + "/status.json"):
            continue
        st = json.load(open(folder + "/status.json"))
        failed = []
        for n in ("req", "resp"):
            p = "%s/%s.verdicts.json" % (folder, n)
            if os.path.exists(p):
                failed += [k for k, v in json.load(open(p))["verdicts"].items() if v["status"] == "fail"]
        name = os.path.basename(folder).split(".r1.")[0]
        print("%s %s: %s%s" % (sweep, name, "complete" if st["state"] == "complete" else "failed (" + st["reason"].split(":")[0].split(" (")[0] + ")",
                               "; failed verdicts: " + ", ".join(sorted(set(failed))) if failed else ""))
P
