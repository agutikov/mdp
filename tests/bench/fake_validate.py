#!/usr/bin/env python3
"""A stand-in for tools/bench/validate/validate.py in the suite's self-test: `fake_validate.py CHECK --runs-dir D --out D` writes OUT/CHECK.txt and exits
$FAKE_VALIDATE_EXIT (default 0). It reads no clock and measures nothing. With FAKE_VALIDATE_HANG=CHECK it writes OUT/hung.pid (its process id) and waits for a signal
instead, in its first invocation only (the self-test ends it as a Ctrl-C does)."""
import os
import sys
import time

argv = sys.argv[1:]
out = argv[argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
if os.environ.get("FAKE_VALIDATE_HANG") == argv[0] and not os.path.exists(os.path.join(out, "hung.pid")):  # the first invocation only: a second one passes
    with open(os.path.join(out, "hung.pid"), "w") as f:
        f.write("%d\n" % os.getpid())
    time.sleep(600)
with open(os.path.join(out, argv[0] + ".txt"), "w") as f:
    f.write("PASS: fake check %s\n" % argv[0])
sys.exit(int(os.environ.get("FAKE_VALIDATE_EXIT", "0")))
