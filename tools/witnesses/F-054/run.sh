#!/usr/bin/env bash
# F-054 witness (against the current tree): the original prints one rate line per second and never stops by itself; the runner kills it `duration` seconds after the start and
# keeps the lines after the first `max(2, int(warm-up) + 1)` (a zero line at the start, a partial interval, the warm-up). With the quick window (1 s, warm-up 0.5 s) the original has
# printed two lines when it is killed and none is kept: the run fails, `the original printed no rate line`. The log is the two `send:` lines of the owner's failed run
# (`cores_iops` quick point, `items/cores_iops-original/`); the runner's own function reads them and the lines a window gives are counted from the second of each line.
# Reads the repository only; nothing is started.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root" <<'PY'
import json, os, sys, tempfile
root = sys.argv[1]
sys.path[:0] = [os.path.join(root, "tools", "bench")]
from lib import runner
LINE = "send: %.6fM pps %.3fMiB/s, %8d %7.3fGiB;  rcvd: 0.007626M pps   5.001MiB/s,     7626   0.005GiB;  data: 0.000000M pps   0.000MiB/s,        0   0.000GiB\n"
run = {"warmup_s": runner.QUICK["warmup_s"], "duration_s": runner.QUICK["duration_s"]}
kill_at = runner.original_kill_at(run) if hasattr(runner, "original_kill_at") else run["duration_s"]
printed = int(kill_at) + 1        # a line at the start and one at each full second
with tempfile.TemporaryDirectory() as d:
    for name in ("req", "resp"):
        with open(os.path.join(d, name + ".log"), "w") as f:
            for i in range(printed):
                f.write(LINE % (0.0 if i == 0 else 0.6 + i / 100, 0, 0, 0))
    try:
        runner.Runner.finish_original(None, run, d, None)
        got = "kept lines: %d" % json.load(open(os.path.join(d, "result.json")))["sender_tx_pps_lines"]
    except runner.RunError as e:
        got = "FAILED: %s" % e
print("quick window %gs, warm-up %gs: the original is killed at %g s, %d lines printed: %s" % (run["duration_s"], run["warmup_s"], kill_at, printed, got))
PY
