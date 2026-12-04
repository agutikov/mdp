#!/usr/bin/env bash
# F-040 witness (against the current tree): one repeat of the committed sweep topology_iops, raw UDP baseline, topology N:1 (four unpaced
# senders, one receiver that ends when every sender's end marker has arrived). The receiver does not end: the runner stops waiting at its
# limit (70 s) and marks the run failed, and the senders' summaries are written. The runner then holds on for longer than that limit
# (perf stat children of the killed processes): the witness says whether the run took longer than 100 s.
# Takes one to twelve minutes. The runs go to a scratch directory that is removed. Needs the benchmark build (tools/bench_build.sh).
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f040.XXXXXX)
trap 'rm -rf "$d"' EXIT
t0=$(date +%s)
python3 "$root/tools/bench/run.py" topology_iops --runs-dir "$d" --only variant=udp_mmsg --only value=N:1 --only repeat=1 >/dev/null 2>&1 || true
t1=$(date +%s)
python3 -I - "$d" "$((t1 - t0))" <<'P'
import glob, json, sys
for f in glob.glob("%s/topology_iops/udp_mmsg.*/status.json" % sys.argv[1]):
    s = json.load(open(f))
    folder = f.rsplit("/", 1)[0]
    senders = len([x for x in glob.glob(folder + "/req*.json") if not x.endswith(".verdicts.json")])
    print("udp_mmsg N:1 one-way: run failed: %s; reason is the receiver still running at the limit: %s; sender summaries written: %d of 4; the runner took longer than 100 s: %s" % (
        "yes" if s["state"] == "failed" else "no", "yes" if "still running: resp" in s["reason"] else "no", senders,
        "yes" if int(sys.argv[2]) > 100 else "no"))
P
