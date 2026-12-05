#!/usr/bin/env bash
# F-055 witness (against the current tree): a profile job started in a lane of the suite's parallel quick pass (`taskset -c LANE profile.py run JOB ...`) takes its CPUs from the lane the
# way the runner does, but without the runner's overcommit: a job whose CPU budget is larger than the lane (`oneway_senders16`: budget 8) stops with `only N CPUs are available to the runner`
# (exit 2) where the sweeps' runs are taken in the same lane with their processes sharing the CPUs. Six CPUs of this host stand for the lane; the job is only planned (`--dry-run`).
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
lane=$(python3 -I -c 'import os; c = sorted(os.sched_getaffinity(0)); print(",".join(str(x) for x in c[1:7]) if len(c) >= 7 else "")')
if [ -z "$lane" ]; then echo "this host has fewer than 7 CPUs: not applicable"; exit 0; fi
for extra in "" "--smoke --parallel 4"; do
    out=$(taskset -c "$lane" python3 "$root/tools/profile/profile.py" run oneway_senders16 --dry-run $extra 2>&1 | grep -v "^  " | grep -v "^note:" | head -1 | sed -e 's/CPUs [0-9,-]*$/CPUs LANE/')
    echo "6 CPUs, profile.py run oneway_senders16 --dry-run ${extra:-(no flag)}: ${out:-exit status $?}"
done
