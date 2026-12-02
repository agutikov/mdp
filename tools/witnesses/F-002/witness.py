#!/usr/bin/env python3
"""F-002: data is never retransmitted.

Sender X -> shim (10 % seeded drop, X -> Y only) -> receiver Y. The shim's trace
lists every data id it saw and whether it dropped it, and every confirmation
entry Y sent back. A dropped id would have to reappear (retransmission) to ever
be confirmed.
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    peer_bin = original_peer()
    x, y, shim, trace = start_chain(peer_bin, ["--drop-fwd", "0.1", "--seed", "7"], 3.0)
    time.sleep(3.8)
    x.stop()
    y.stop()
    shim.stop()
    tr = read_trace(trace)
    os.unlink(trace)
    seen, dropped, passed, confirmed = {}, set(), set(), set()
    for t in tr:
        if t["dir"] == "fwd" and t["kind"] == "data":
            seen[t["id"]] = seen.get(t["id"], 0) + 1
            (dropped if t["action"] == "DROP" else passed).add(t["id"])
        elif t["dir"] == "rev" and t["kind"] == "confirm":
            confirmed.update(t["ids"])
    repeated = [i for i, n in seen.items() if n > 1]
    again = dropped & passed
    unconfirmed_dropped = dropped - confirmed
    note("data ids seen by shim %d, dropped %d, forwarded %d, confirmed by receiver %d"
         % (len(seen), len(dropped), len(passed), len(confirmed)))
    note("ids sent more than once: %d; dropped ids forwarded later: %d" % (len(repeated), len(again)))
    refs = source_lines(r"transmissions|mdp_transmission")
    note("source references: " + "; ".join("%d: %s" % (n, l.strip()) for n, l in refs))
    say("data packets dropped by the shim: %s" % ("some" if dropped else "none"))
    say("data ids the sender sent more than once (retransmissions): %d" % len(repeated))
    say("dropped ids that were forwarded later: %d" % len(again))
    say("dropped ids that the receiver confirmed: %d" % len(dropped & confirmed))
    say("dropped ids still unconfirmed when the run ended: %s" % ("all" if unconfirmed_dropped == dropped else "not all"))
    say("source references to the transmissions map or struct (declarations only): %d" % len(refs))


run_witness(main)
