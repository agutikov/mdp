#!/usr/bin/env bash
# F-017 witness (against the current build; its expected output records the fixed behaviour): in a
# request/response run the responder's cpu_ns_per_msg divided the CPU of the window by the requests
# it received only; the responses it sent were not counted (tx_messages counts the load a peer
# generates, not the answers), although the field is defined per message sent plus message received.
# The requester sends and receives one message per request and was not affected. The check is also
# in tests/peer/run_peer_tests.py (responder_cpu_per_message) and tests/metrics/metric_checks.py
# (cpu_per_message_handled, on every run).
# PEER overrides the mdp_peer path.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
peer=${PEER:-$root/build/src/peer/mdp_peer}
d=$(mktemp -d /tmp/f017.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$d"' EXIT
"$peer" --listen 127.0.0.1:19420 --quiet --expect-sources 1 --json "$d/r.json" >/dev/null 2>&1 &
sleep 0.3
"$peer" --listen 127.0.0.1:19421 --dest 127.0.0.1:19420 --quiet --pattern reqresp --size 4KiB --count 5000 \
    --outstanding 16 --json "$d/s.json" >/dev/null 2>&1
wait
python3 - "$d/r.json" "$d/s.json" <<'P'
import json, sys
r = json.load(open(sys.argv[1]))
s = json.load(open(sys.argv[2]))
cpu = (r["cpu_user_s"] + r["cpu_system_s"]) * 1e9   # the whole process; the window covers nearly all of it
rx, tx = r["rx_messages"], r["responses_sent"]
near = lambda a, b: abs(a - b) <= 0.25 * b
print("runs clean: %s" % ("yes" if r["exit_status"] == 0 and s["exit_status"] == 0 else "no"))
print("responder sent responses: %s" % ("yes" if tx >= 5000 else "no"))
print("requester cpu_ns_per_msg is the CPU over messages sent plus received: %s" % (
    "yes" if near(s["cpu_ns_per_msg"] * (s["tx_messages"] + s["rx_messages"]), (s["cpu_user_s"] + s["cpu_system_s"]) * 1e9) else "no"))
print("responder cpu_ns_per_msg is the CPU over messages sent plus received: %s" % (
    "yes" if near(r["cpu_ns_per_msg"] * (rx + tx), cpu) else "no"))
print("responder cpu_ns_per_msg is the CPU over the requests received only: %s" % (
    "yes" if near(r["cpu_ns_per_msg"] * rx, cpu) else "no"))
print("responder rx_messages %d responses_sent %d cpu_ns_per_msg %.0f cpu_s %.3f" % (rx, tx, r["cpu_ns_per_msg"], cpu / 1e9), file=sys.stderr)
P
