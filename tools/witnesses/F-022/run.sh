#!/usr/bin/env bash
# F-022 witness (against the current tree, on a clean checkout): nine repeats of one point of the committed sweep msgsize_iops
# (the library, one-way 1 KiB messages, --quick) taken by the harness validation's `noise` check; the verdict lines say whether
# they agree within the sweep's 10 % range / median, and whether the frequency of the CPUs explains the spread. The numbers
# (and so the verdict) depend on the host: on a `balanced` laptop the range is above 10 %. Takes about a minute.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f022.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/validate/validate.py" noise --runs-dir "$d" | grep -E '^(PASS|FAIL): the repeats|^range / median|^the frequency' | sed -E 's/\(([0-9.]+) %\)/(N %)/; s/[0-9]+\.[0-9] %/N %/g'
