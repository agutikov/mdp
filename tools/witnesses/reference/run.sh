#!/usr/bin/env bash
# Reference numbers of the original (tag mdp-original), 1:1 on loopback at
# default settings: sender X (generates 1024-byte data packets as fast as it can)
# -> receiver Y. NOT a baseline and NOT goodput: packets/s on the wire.
# Usage: run.sh [seconds] [repetitions]      (defaults 8, 3)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
secs=${1:-8}; reps=${2:-3}
peer=$("$here/../../build_original.sh")
cpu0=/sys/devices/system/cpu/cpu0/cpufreq
echo "governor: $(cat $cpu0/scaling_governor 2>/dev/null || echo unreadable)  driver: $(cat $cpu0/scaling_driver 2>/dev/null || echo ?)"
echo "no_turbo: $(cat /sys/devices/system/cpu/intel_pstate/no_turbo 2>/dev/null || echo ?)  cpu model: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | xargs)"
echo "loopback qdisc: $(tc qdisc show dev lo 2>/dev/null | head -1 || echo unreadable)"
scratch=$(mktemp -d /tmp/ref-orig.XXXXXX)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$scratch"' EXIT
run() { # label, Y cpus, X cpus ("" = unpinned)
    local label=$1 ycpu=$2 xcpu=$3 yp xp
    yp=$(python3 -c 'import socket;s=socket.socket(2,2);s.bind(("127.0.0.1",0));print(s.getsockname()[1])')
    xp=$(python3 -c 'import socket;s=socket.socket(2,2);s.bind(("127.0.0.1",0));print(s.getsockname()[1])')
    local ypre=() xpre=()
    [ -n "$ycpu" ] && ypre=(taskset -c "$ycpu")
    [ -n "$xcpu" ] && xpre=(taskset -c "$xcpu")
    "${ypre[@]}" stdbuf -oL "$peer" 127.0.0.1 "$yp" >"$scratch/y.out" 2>&1 &
    local ypid=$!
    sleep 0.5
    "${xpre[@]}" stdbuf -oL "$peer" 127.0.0.1 "$xp" 127.0.0.1 "$yp" >"$scratch/x.out" 2>&1 &
    local xpid=$!
    sleep "$secs"
    kill "$xpid" "$ypid" 2>/dev/null || true
    wait "$xpid" "$ypid" 2>/dev/null || true
    python3 - "$label" "$scratch/x.out" "$scratch/y.out" <<'P'
import re, sys
def series(path, key):
    v = []
    for l in open(path):
        m = re.search(key + r": ([\d.]+)M pps\s+([\d.]+)MiB/s", l)
        if m and l.startswith("send:"):
            v.append((float(m.group(1)) * 1e6, float(m.group(2))))
    return v[2:] or v  # drop the zero line printed at start and the receiver's partial first interval
def mean(v, i): return sum(x[i] for x in v) / len(v) if v else float("nan")
x, y = series(sys.argv[2], "send"), series(sys.argv[3], "rcvd")
yd = series(sys.argv[3], "data")
print("%-26s sender tx %.3f Mpkt/s %.0f MiB/s | receiver rx %.3f Mpkt/s %.0f MiB/s | receiver data %.3f Mpkt/s (n=%d intervals)"
      % (sys.argv[1], mean(x, 0) / 1e6, mean(x, 1), mean(y, 0) / 1e6, mean(y, 1), mean(yd, 0) / 1e6, len(x)))
P
}
for i in $(seq "$reps"); do
    run "pinned Y=2,4 X=6,8 (#$i)" 2,4 6,8
    run "unpinned (#$i)" "" ""
done
