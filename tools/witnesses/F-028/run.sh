#!/usr/bin/env bash
# F-028 witness (against the current tree): the harness validation (tools/bench/validate) decides whether its numbers are results
# from the mains adapter and the platform profile only; the runner (tools/bench/lib/hostenv.py) also reads the governor of the
# run's CPUs. On a host in the performance profile whose governor is `powersave` the two say different things about the same
# state. This prints whether they agree (the check of vlib.power() against hostenv.power_state() on every CPU this process may use).
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 - "$root" <<'P'
import os, sys
root = sys.argv[1]
sys.path[:0] = [root + "/tools/bench", root + "/tools/bench/validate"]
import vlib
from lib import hostenv
validate_orientation, label = vlib.power()
runner_orientation = hostenv.power_state(sorted(os.sched_getaffinity(0)))["orientation_only"]
print("validate.py says orientation only: %s; the runner says: %s; they agree: %s" % (
    "yes" if validate_orientation else "no", "yes" if runner_orientation else "no", "yes" if validate_orientation == runner_orientation else "no"))
P
