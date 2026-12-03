#!/usr/bin/env bash
# F-026 witness (against the current tree): a sweep whose varied or pinned `cores` is the word `unrestricted` (the last value of
# the ideas' CPU-core row: cores_iops, reqresp_cores) is planned, but the runner turns the budget into a CPU set with a slice by
# the word: it ends with a TypeError traceback instead of running the point or refusing it with a reason. This plans one run of
# the point, nothing is started (--dry-run), and prints the CPU line of the plan or the error.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
out=$(python3 "$root/tools/bench/run.py" reqresp_cores --dry-run --only variant=tcp_framed --only value=unrestricted --only repeat=1 2>&1)
status=$?
if [ $status -eq 0 ]; then
    echo "dry run of cores=unrestricted: planned, $(printf '%s\n' "$out" | grep -c '^  cpus ') cpu line"
else
    echo "dry run of cores=unrestricted: failed ($(printf '%s\n' "$out" | tail -1 | cut -d: -f1))"
fi
