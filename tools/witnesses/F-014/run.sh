#!/usr/bin/env bash
# F-014 witness (against the current build, not the original): a sender with a
# seeded drop filter retransmits about 10 % of its blocks; its summary's
# retransmitted_bytes_share must follow (before the fix it read near zero). The
# check is also in tests/peer/run_peer_tests.py (retransmitted_share_with_filter).
# PEER overrides the mdp_peer path.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f014.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$d"' EXIT
fast="packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60"
"$peer" --listen 127.0.0.1:19400 --quiet --expect-sources 1 --config "$fast" >/dev/null 2>&1 &
sleep 0.3
"$peer" --listen 127.0.0.1:19401 --dest 127.0.0.1:19400 --quiet --size 1MiB --count 10 \
    --drop-rate 0.10 --seed 3 --config "$fast" --json "$d/s.json" >/dev/null 2>&1
wait
python3 - "$d/s.json" <<'P'
import json, sys
j = json.load(open(sys.argv[1]))
c = j["stats"]["counters"]
first = 10 * 1024  # 10 messages of 1 MiB at 1024 payload bytes per block
real = c["blocks_retransmitted"] / (first + c["blocks_retransmitted"])
share = j["retransmitted_bytes_share"]
print("sender retransmitted blocks: %s" % ("yes" if c["blocks_retransmitted"] > 0 else "no"))
print("filter dropped datagrams: %s" % ("yes" if c["filter_tx_dropped"] > 0 else "no"))
print("retransmitted_bytes_share below a tenth of the retransmitted block share: %s" % ("yes" if share < real / 10 else "no"))
print("retransmitted_bytes_share is the library's retransmitted bytes over the bytes decided: %s" % ("yes" if abs(share - c["tx_decided_retransmission_bytes"] / c["tx_decided_bytes"]) <= 1e-9 else "no"))
print("exit status: %d" % j["exit_status"], file=sys.stderr)
print("blocks_sent %d blocks_retransmitted %d real share %.4f reported share %.6f" % (c["blocks_sent"], c["blocks_retransmitted"], real, share), file=sys.stderr)
P
