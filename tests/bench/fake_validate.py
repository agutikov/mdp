#!/usr/bin/env python3
"""A stand-in for tools/bench/validate/validate.py in the suite's self-test: `fake_validate.py CHECK --runs-dir D --out D` writes OUT/CHECK.txt and exits
$FAKE_VALIDATE_EXIT (default 0). It reads no clock and measures nothing."""
import os
import sys

argv = sys.argv[1:]
out = argv[argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
with open(os.path.join(out, argv[0] + ".txt"), "w") as f:
    f.write("PASS: fake check %s\n" % argv[0])
sys.exit(int(os.environ.get("FAKE_VALIDATE_EXIT", "0")))
