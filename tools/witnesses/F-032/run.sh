#!/usr/bin/env bash
# F-032 witness (against the current tree; its expected output records the fixed behaviour): the collectors' host window
# (`tools/collect/kernelnet.py`, `HostWindow`) reads /proc/softirqs twice. The kernel's counters are 32 bits wide; the window is
# the sum of the per-CPU differences modulo 2^32 (it was the difference of the sums, which is negative when one CPU's counter wraps
# inside the window and made the run record fail its schema: `softirq.net_rx` below its minimum of 0). Canned /proc/softirqs texts (no host state is read for them): CPU0 at 4294967290 then 10
# (a wrap: 16 softirqs ran), CPU1 at 100 then 150 (50 ran); the true count of the window is 66.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
python3 -I - "$root/tools/collect" <<'P'
import sys
sys.path.insert(0, sys.argv[1])
import common, kernelnet
texts = iter(["          CPU0       CPU1\n    NET_RX:  4294967290        100\n    NET_TX:          0          0\n",
              "          CPU0       CPU1\n    NET_RX:         10        150\n    NET_TX:          0          0\n"])
orig = common.read_text
common.read_text = lambda p: (next(texts), None) if p == "/proc/softirqs" else orig(p)
w = kernelnet.HostWindow()
w.start()
r = w.stop()
print("softirq net_rx over the window: %d (true count 66)" % r["softirq"]["net_rx"])
P
