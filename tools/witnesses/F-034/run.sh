#!/usr/bin/env bash
# F-034 witness (against the current tree): one row of the committed sweep loss_wide, the library's one-way 1 KiB messages at 50 % loss
# (the library's packet filter, each peer drops what it sends). The sender's 30 s drain ends with messages still outstanding and the
# sender exits; the responder waits for the source's end, which never completes, and the run FAILS by the runner's timeout (duration,
# drain and grace: 70 s): no responder record, no number. Takes about 80 s. The runs go to a scratch directory that is removed.
# The counts depend on the host; the lines printed do not.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f034.XXXXXX)
trap 'rm -rf "$d"' EXIT
python3 "$root/tools/bench/run.py" loss_wide --runs-dir "$d" --only variant=unoptimized --only value=50 --only repeat=1 2>&1 \
    | sed -n 's/^\[1\/1\] [^:]*: \(FAILED: timeout after [0-9]* s\).*/\1/p; s/^\[1\/1\] [^:]*: \(complete\).*/\1/p' || true
if grep -q "messages still outstanding after the drain" "$d"/loss_wide/*/req.log; then
    echo "the sender's drain ended with messages outstanding: yes"
else
    echo "the sender's drain ended with messages outstanding: no"
fi
