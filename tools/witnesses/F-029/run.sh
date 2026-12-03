#!/usr/bin/env bash
# F-029 witness (against the current tree, on a clean checkout): takes of the harness validation's `noise` check (the library's
# one-way 1 KiB point of msgsize_iops, --quick, 3 repeats per take, with the observer that reads /proc and the CPUs' frequency
# every 20 ms beside the collectors). A run whose record cannot be built because the sender's own series reads more resident memory
# than the collectors' peak (+2 % and a page) fails with "the series reads N bytes resident, the collectors' peak is M": the runner
# marks the run failed (it runs again when invoked again) and the check ends with a traceback. The same runs without the observer
# (60 runs) did not show it. TAKES (default 8) takes, stopping at the first failure; the occurrence is intermittent, the output
# says whether one was seen. Takes about five minutes.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f029.XXXXXX)
trap 'rm -rf "$d"' EXIT
seen=no
for i in $(seq 1 "${TAKES:-8}"); do
    python3 "$root/tools/bench/validate/validate.py" noise --runs-dir "$d/t$i" >/dev/null 2>&1
    if grep -rqs "the series reads .* bytes resident, the collectors' peak is" "$d"/t$i/noise/*/msgsize_iops/*/status.json; then
        seen=yes
        break
    fi
done
echo "a run failed with the series above the collectors' peak: $seen"
