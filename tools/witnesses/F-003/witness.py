#!/usr/bin/env python3
"""F-003: received messages are not queued for the application.

Sender X -> receiver Y directly (no shim) for 3 s. If Y kept the messages (as the
list `rcvd` suggests), its resident memory would grow by about the payload bytes
received. It does not: the copy is made and discarded. The original has no
function that hands a received message to the caller either (public header).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    peer_bin = original_peer()
    py, px = free_port(), free_port()
    y = peer_proc(peer_bin, py)
    time.sleep(0.4)
    rss0 = y.rss_kb()
    x = peer_proc(peer_bin, px, py)
    time.sleep(3.0)
    rss1 = y.rss_kb()
    text = y.text()
    x.stop()
    y.stop()
    m = [re.search(r"data:.*?,\s+(\d+)\s", l) for l in text.splitlines() if "data:" in l]
    packets = int(m[-1].group(1)) if m else 0
    bytes_in = packets * 1024
    grown = (rss1 - rss0) * 1024
    note("data packets received %d (%.0f MiB of payload); receiver RSS %d -> %d KiB"
         % (packets, bytes_in / 2**20, rss0, rss1))
    say("receiver took in at least 100000 data packets: %s" % ("yes" if packets >= 100000 else "no"))
    say("receiver memory growth below a quarter of the payload received: %s" % ("yes" if grown < bytes_in / 4 else "no"))
    push = source_lines(r"rcvd\.push_back|rcvd\.emplace")
    live = [(n, l) for n, l in push if not l.strip().startswith("//")]
    say("uncommented source lines that append to the per-peer received list: %s"
        % (", ".join("%d: %s" % (n, l.strip()) for n, l in live) or "none"))
    say("commented-out append: %s" % (", ".join("%d: %s" % (n, l.strip()) for n, l in push if (n, l) not in live) or "none"))
    pop = source_lines(r"rcvd\b")
    note("all mentions of rcvd: " + "; ".join("%d: %s" % (n, l.strip()) for n, l in pop))
    hdr = open(os.path.join(original_dir(), "include/mdp.h")).read()
    fns = re.findall(r"^\w[\w:<> ]*\s+(mdp_\w+)\(", hdr, re.M)
    say("public functions of the original header: %s" % ", ".join(sorted(set(fns))))


run_witness(main)
