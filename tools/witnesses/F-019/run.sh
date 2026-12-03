#!/usr/bin/env bash
# F-019 witness (against the current tree): the runner starts the loss shim with the duration spelled with a unit
# (`--duration 34s`, the plan's own formatting of times); tools/udp_shim.py reads plain seconds, so a sweep with
# loss_via = shim fails at the start of every run with a usage error. This prints what the plan passes and whether
# the shim accepts it. PLAN overrides the sweep file.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
sweep=${SWEEP:-$root/tools/bench/sweeps/loss_wide_shim.toml}
args=$(python3 "$root/tools/bench/plan.py" "$sweep" --json | python3 -c '
import json, sys
plan = json.load(sys.stdin)
run = next(r for r in plan if r["variant"] == "udp_mmsg" and r["vary"] == {"loss": 5})
shim = next(p for p in run["processes"] if p["name"] == "shim")
i = shim["argv"].index("--duration")
print(shim["argv"][i + 1])
')
echo "the plan passes the shim --duration $args"
if python3 "$root/tools/udp_shim.py" --listen 127.0.0.1:0 --target 127.0.0.1:9 --duration "$args" --seed 1 >/dev/null 2>&1 </dev/null & pid=$!; then
    sleep 0.5
    if kill -0 "$pid" 2>/dev/null; then
        echo "the shim accepts it: yes"
        kill "$pid" 2>/dev/null || true
    else
        echo "the shim accepts it: no"
    fi
    wait "$pid" 2>/dev/null || true
fi
