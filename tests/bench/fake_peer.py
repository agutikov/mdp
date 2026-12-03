#!/usr/bin/env python3
"""A stand-in for mdp_peer whose behaviour is known: it takes the flags of a run's command line, binds the UDP port it is
told to listen on, logs that it started (with its pid, role and the CPUs it may run on) to $FAKE_LOG, and then does what
$FAKE_MODE says:

  ok      the requester (a process with --dest) lives for $FAKE_SECONDS (default 0.3) and exits 0; the responder lives
          a little longer and exits 0 after it
  crash   the requester exits with status 3 at once
  hang    both sleep for a long time (only a kill ends them)

$FAKE_WIDEN=1 makes it give itself every CPU of the host before it binds its port (a process that escapes its pinning: the
runner must flag the placement).

It writes no summary: the runner's tests use it with --no-record to hold the orchestration (order, pinning, refusals,
cleanup) without a measurement.
"""
import os
import socket
import sys
import time


def main():
    argv = sys.argv[1:]
    listen = argv[argv.index("--listen") + 1]
    host, port = listen.rsplit(":", 1)
    role = "req" if "--dest" in argv else "resp"
    if os.environ.get("FAKE_WIDEN"):
        os.sched_setaffinity(0, range(os.cpu_count() or 1))
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((host, int(port)))
    with open(os.environ["FAKE_LOG"], "a") as f:
        cpus = ",".join(str(c) for c in sorted(os.sched_getaffinity(0)))
        f.write("start %s pid=%d cpus=%s t=%.3f args=%s\n" % (role, os.getpid(), cpus, time.monotonic(), " ".join(argv)))
    mode = os.environ.get("FAKE_MODE", "ok")
    seconds = float(os.environ.get("FAKE_SECONDS", "0.3"))
    if mode == "hang":
        time.sleep(1000)
    if mode == "crash" and role == "req":
        return 3
    time.sleep(seconds + (0.2 if role == "resp" else 0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
