#!/usr/bin/env bash
# F-020 witness (against the current tree): one row of the committed sweep loss_wide_shim, raw UDP (udp_raw) at 5 % loss through
# tools/udp_shim.py. The sender is not paced, the shim (Python, one thread) forwards about 30 thousand datagrams per second and
# is overrun; it is still forwarding when its own --duration ends, and the receiver's drain (30 s after its last datagram)
# ends after the runner's limit (duration + grace): the run FAILS with a timeout, loudly, and no number is produced.
# Takes about 80 s. The runs go to a scratch directory that is removed. RUNNER_ARGS adds flags (e.g. --grace 120).
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
d=$(mktemp -d /tmp/f020.XXXXXX)
trap 'rm -rf "$d"' EXIT
# shellcheck disable=SC2086
python3 "$root/tools/bench/run.py" loss_wide_shim --runs-dir "$d" --only variant=udp_raw --only value=5 --only repeat=1 ${RUNNER_ARGS:-} 2>&1 \
    | sed -n 's/^\[1\/1\] [^:]*: \(FAILED: timeout after [0-9]* s\).*/\1/p; s/^\[1\/1\] [^:]*: \(complete\).*/\1/p'
