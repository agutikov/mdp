#!/usr/bin/env python3
"""F-001: the watermark is the maximum confirmed id, not (smallest id still
unconfirmed) - 1.

Sender X sends ids 1, 2, 3, ... through the shim to receiver Y. The shim removes
Y's confirmation entry for id 3 (and nothing else) from every packet on the way
back, so X never learns that 3 arrived. The watermark X announces to Y
(first word of every service packet) should stay at 2 while 3 is unconfirmed.
It jumps to the largest confirmed id instead, Y trims its stored confirmation
of 3 and never repeats it: id 3 is abandoned unconfirmed.
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403

HOLE = 3


def attempt(peer_bin):
    x, y, shim, trace = start_chain(peer_bin, ["--strip-confirm-ids", str(HOLE), "--seed", "1"], 2.5)
    time.sleep(3.2)
    xtext = x.text()
    x.stop()
    y.stop()
    shim.stop()
    tr = read_trace(trace)
    os.unlink(trace)
    return tr, xtext


def main():
    peer_bin = original_peer()
    for n in range(5):
        tr, xtext = attempt(peer_bin)
        data3 = [t for t in tr if t["dir"] == "fwd" and t["kind"] == "data" and t.get("id") == HOLE
                 and t["action"] == "PASS"]
        rev_conf = [t for t in tr if t["dir"] == "rev" and t["kind"] == "confirm"]
        if data3 and any(HOLE in t["ids"] for t in rev_conf):
            break
        note("attempt %d: id %d or its confirmation was lost on the host loopback, retrying" % (n, HOLE))
    entries3 = sum(t["ids"].count(HOLE) for t in rev_conf)
    stripped3 = sum(1 for t in rev_conf if "stripped=" in t["line"] and HOLE in t["ids"])
    fwd_w = [t["W"] for t in tr if t["dir"] == "fwd" and t["kind"] == "confirm"
             and t["action"] == "PASS" and t["W"] is not None]
    over = [w for w in fwd_w if w >= HOLE]
    after_first = False
    repeats = 0  # entries of id 3 sent by Y after X first announced W >= 3
    for t in tr:
        if t["dir"] == "fwd" and t["kind"] == "confirm" and t["W"] is not None and t["W"] >= HOLE:
            after_first = True
        if after_first and t["dir"] == "rev" and t["kind"] == "confirm":
            repeats += t["ids"].count(HOLE)
    note("data %d forwarded: %d; entries for %d sent by receiver: %d (all stripped: %s); "
         "first watermark >= %d: %s; entries for %d after it: %d; max watermark seen: %s"
         % (HOLE, len(data3), HOLE, entries3, stripped3 == entries3, HOLE, over[:1], HOLE, repeats,
            max(fwd_w) if fwd_w else None))
    note("sender's own peer line: " + [l for l in xtext.splitlines() if l.startswith("peer")][-1])
    say("data id %d reached the receiver: %s" % (HOLE, "yes" if data3 else "no"))
    say("receiver sent a confirmation entry for id %d: %s" % (HOLE, "yes" if entries3 else "no"))
    say("confirmation entries of id %d that reached the sender: %d" % (HOLE, entries3 - stripped3))
    say("sender announced watermark >= %d (correct value: %d): %s" % (HOLE, HOLE - 1, "yes" if over else "no"))
    last = max((i for i, t in enumerate(rev_conf) if HOLE in t["ids"]), default=-1)
    note("last packet carrying id %d: %d of %d confirmation packets" % (HOLE, last, len(rev_conf)))
    say("receiver stopped repeating id %d (last entry before the final quarter of its confirmation packets): %s"
        % (HOLE, "yes" if 0 <= last < 0.75 * len(rev_conf) else "no"))


run_witness(main)
