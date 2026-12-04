#!/usr/bin/env python3
"""A stand-in for tools/profile/profile.py in the suite's self-test: `fake_profile.py run JOB --out DIR [...]` makes DIR with summary.txt, appends its
arguments to $FAKE_PROFILE_LOG and exits $FAKE_PROFILE_EXIT (default 0)."""
import os
import sys

argv = sys.argv[1:]
out = argv[argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
with open(os.path.join(out, "summary.txt"), "w") as f:
    f.write("fake profile of %s\n" % argv[1])
with open(os.environ["FAKE_PROFILE_LOG"], "a") as f:
    f.write(" ".join(argv) + "\n")
sys.exit(int(os.environ.get("FAKE_PROFILE_EXIT", "0")))
