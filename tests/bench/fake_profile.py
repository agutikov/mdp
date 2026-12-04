#!/usr/bin/env python3
"""A stand-in for tools/profile/profile.py in the suite's self-test: `fake_profile.py run JOB --out DIR [...]` makes DIR with summary.txt, appends its
arguments to $FAKE_PROFILE_LOG and exits $FAKE_PROFILE_EXIT (default 0)."""
import os
import sys
import time

argv = sys.argv[1:]
out = argv[argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
with open(os.path.join(out, "summary.txt"), "w") as f:
    f.write("fake profile of %s\n" % argv[1])
with open(os.environ["FAKE_PROFILE_LOG"], "a") as f:
    f.write(" ".join(argv) + "\n")
events = os.environ.get("FAKE_EVENTS")  # as the stand-in runner's: `start profile:JOB DIR CPUS 1` and `end ...`, one append each (the order of the lines is the order of the events)
if events:
    def event(text):
        fd = os.open(events, os.O_WRONLY | os.O_APPEND | os.O_CREAT)
        os.write(fd, text.encode())
        os.close(fd)
    event("start profile:%s %s %s 1\n" % (argv[1], out, ",".join(str(c) for c in sorted(os.sched_getaffinity(0)))))
    if "--no-allocs" not in argv and os.environ.get("FAKE_SLOW_PROFILE"):
        time.sleep(0.4)
    event("end profile:%s %s\n" % (argv[1], out))
sys.exit(int(os.environ.get("FAKE_PROFILE_EXIT", "0")))
