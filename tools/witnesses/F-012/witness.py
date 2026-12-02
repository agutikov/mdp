#!/usr/bin/env python3
"""F-012: a second sender run from the same address against a receiver that
stays up does not get its messages delivered.

Runs the current build (build/src/peer/mdp_peer; `ninja -C build` first), not the
original: the finding was reported against it. One receiver per case, a sender A
that sends COUNT_A messages and ends, then a sender B with the same listen
address (source number 7777) that sends COUNT_B. The receiver is stopped with
SIGTERM, which makes it write its summary and statistics.

Cases:
  same     B starts right after A on A's address.
  port     B starts right after A on another port.
  owner    as same, with the owner's load: A sends 150000 messages, B runs
           closed loop at full rate for 2 s (its window is 4096 messages).
  late     B starts on A's address after the receiver's peer_heartbeat_timeout
           (2 s here), and the receiver evicted the idle peer.

Numbers that vary go to stderr; stdout carries only the invariants.
"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403

COUNT_A = 20000
COUNT_B = 10
SRC_B = 7777


def peer_bin():
    path = os.path.join(ROOT, "build", "src", "peer", "mdp_peer")
    if not os.path.exists(path):
        raise RuntimeError("build the current peer first: ninja -C build")
    return path


def sender(binary, listen, dest, count, src, json_path, duration=None):
    run = ["--count", str(count)] if duration is None else ["--duration", duration]
    return Proc([binary, "--quiet", "--listen", "%s:%d" % (LOOP, listen), "--dest", "%s:%d" % (LOOP, dest),
                 "--rate", "max", "--size", "1KiB", "--id", str(src),
                 "--drain-timeout", "3s" if duration else "8s", "--json", json_path] + run)


def case(name, b_port_same, wait_s, tmp, count_a=COUNT_A, b_duration=None):
    binary = peer_bin()
    rport, aport = free_port(), free_port()
    bport = aport if b_port_same else free_port()
    rjson, ajson, bjson = (os.path.join(tmp, "%s-%s.json" % (name, n)) for n in "rab")
    r = Proc([binary, "--quiet", "--listen", "%s:%d" % (LOOP, rport), "--config", "peer_heartbeat_timeout=2s",
              "--json", rjson])
    time.sleep(0.5)
    a = sender(binary, aport, rport, count_a, 1111, ajson)
    a.p.wait(60)
    time.sleep(wait_s)
    b = sender(binary, bport, rport, COUNT_B, SRC_B, bjson, b_duration)
    b.p.wait(60)
    time.sleep(0.2)
    r.stop()
    rj, bj = json.load(open(rjson)), json.load(open(bjson))
    c = rj["stats"]["counters"]
    got = sum(s["received"] for s in rj["sources"] if s["src"] == SRC_B)
    note("%s: B sent %d, B counts confirmed %d delivered-confirmed %d; receiver delivered %d of B, "
         "stale_dropped %d, peers_evicted %d" % (name, bj["tx_messages"], bj["tx_confirmed"],
                                                  bj["tx_delivered_confirmed"], got, c["stale_dropped"],
                                                  c["peers_evicted"]))
    return bj, got, c


def main():
    import tempfile
    with tempfile.TemporaryDirectory(prefix="f012-") as tmp:
        bj, got, c = case("owner", True, 0.2, tmp, count_a=150000, b_duration="2s")
        say("owner B sent only its first window of 4096 messages: %s" % ("yes" if bj["tx_messages"] == 4096 else "no"))
        say("owner B has no message confirmed (rate 0): %s" % ("yes" if bj["tx_confirmed"] == 0 else "no"))
        say("owner receiver delivered none of B and dropped stale datagrams: %s"
            % ("yes" if got == 0 and c["stale_dropped"] > 0 else "no"))
        for name, same, wait_s in (("same", True, 0.2), ("port", False, 0.2), ("late", True, 6.0)):
            bj, got, c = case(name, same, wait_s, tmp)
            say("%-5s receiver delivered all %d messages of B: %s" % (name, COUNT_B, "yes" if got == COUNT_B else "no"))
            say("%-5s receiver dropped stale datagrams: %s" % (name, "yes" if c["stale_dropped"] > 0 else "no"))
            say("%-5s B reports all messages confirmed: %s" % (
                name, "yes" if bj["tx_confirmed"] == COUNT_B else "no"))
            if name == "late":
                say("%-5s receiver evicted the idle peer: %s" % (name, "yes" if c["peers_evicted"] > 0 else "no"))


run_witness(main)
