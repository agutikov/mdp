#!/usr/bin/env bash
# F-015 witness (against the current build, not the original): tx_delivered_confirmed
# of mdp_peer counts every delivered confirmation (the end-of-stream marker too),
# while tx_confirmed and tx_messages count load messages only, so a clean run
# reports more delivered confirmations than messages sent. PEER overrides the mdp_peer path.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f015.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$d"' EXIT
"$peer" --listen 127.0.0.1:19410 --quiet --expect-sources 1 >/dev/null 2>&1 &
sleep 0.3
"$peer" --listen 127.0.0.1:19411 --dest 127.0.0.1:19410 --quiet --size 64 --count 100 --json "$d/s.json" >/dev/null 2>&1
wait
python3 - "$d/s.json" <<'P'
import json, sys
j = json.load(open(sys.argv[1]))
print("run clean: %s" % ("yes" if j["exit_status"] == 0 else "no"))
print("tx_confirmed equals tx_messages: %s" % ("yes" if j["tx_confirmed"] == j["tx_messages"] else "no"))
print("tx_delivered_confirmed above tx_messages: %s" % ("yes" if j["tx_delivered_confirmed"] > j["tx_messages"] else "no"))
print("tx_messages %d tx_confirmed %d tx_delivered_confirmed %d" % (j["tx_messages"], j["tx_confirmed"], j["tx_delivered_confirmed"]), file=sys.stderr)
P
