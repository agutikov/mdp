#!/usr/bin/env bash
# F-059 witness (against the current tree; its expected output records the fixed behaviour): `test_smoke` of tests/bench/test_suite.py takes its runs with the real runner (the stand-in peer as every program) and reads the host's own /proc/stat
# for the busy share of the run's CPUs before the start: on a host that is busy (the gate's other steps, the owner's own work) the run is flagged `noisy_neighbour`, the suite sets it aside and
# takes it again, and the check of `--redo` (`aside/msgsize_iops` holds one run) fails although nothing is wrong. The witness runs the test once with one busy loop per CPU for its
# duration (about 20 s); the output is the state of the check, which says whether the host's load decided it. Writes to a scratch directory that is removed.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f059.XXXXXX)
pids=()
trap 'kill "${pids[@]}" 2>/dev/null; rm -rf "$d"' EXIT
for _ in $(seq "$(nproc)"); do python3 -I -c 'while True: pass' & pids+=($!); done
sleep 1
python3 -I - "$root" "$d" <<'PY' 2>&1 | grep -E "^(--redo|result)" | sed -e 's/ (exit [0-9]*)//'
import os, sys
root, d = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tests", "bench")]
sys.argv = ["x"]
import test_suite as ts
ts.test_smoke(d)
print("result: the check of --redo %s on a busy host" % ("failed" if any(f.startswith("--redo") for f in ts.failures) else "passed"))
PY
