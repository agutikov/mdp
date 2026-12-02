#!/usr/bin/env python3
"""F-007: peers are never removed and are created by any packet.

(a) 20 throwaway sockets each send one heartbeat-shaped datagram (service +
    confirmation flags, one word) to a receiver: it creates 20 peers.
(b) 19 of the sockets are closed; the 20th stays silent, 11 s pass (the declared
    heartbeat timeout is 10 s): all 20 peers are still in the receiver's table
    and the silent socket still gets a heartbeat about every 100 ms.
(c) one socket sends data datagrams with ids 1, 2, ... and never a watermark
    until the receiver dies at its 1,000,000-pending-confirmations limit (exit(1)).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403

N = 20


def main():
    peer_bin = original_peer()
    port = free_port()
    p = peer_proc(peer_bin, port)
    time.sleep(0.5)
    socks = [Raw(port) for _ in range(N)]
    for _ in range(3):
        for s in socks:
            s.send(heartbeat_pkt(0))
        time.sleep(0.05)
    time.sleep(0.5)
    created = set(re.findall(r"new peer (127\.0\.0\.1:\d+)", p.text()))
    say("peers created by %d heartbeat-shaped datagrams: %d" % (N, len(created)))
    keep = socks[0]
    for s in socks[1:]:
        s.s.close()
    keep.log.clear()
    t_end = time.monotonic() + 11.0
    while time.monotonic() < t_end:
        keep.pump(0.05)
    quiet_from = time.monotonic()
    keep.log.clear()
    keep.pump(1.0)
    beats = sum(1 for _, pk in keep.log if pk and pk.get("entries") == [])
    listed = set(re.findall(r"^peer \d+ (127\.0\.0\.1:\d+):", p.text(), re.M))
    last_dump = [m for m in re.findall(r"^peer \d+ (127\.0\.0\.1:\d+):", p.text()[-3000:], re.M)]
    note("heartbeats received in the last second, 11 s after the only datagram: %d" % beats)
    say("peers still listed 11 s after the senders went silent: %d" % len(set(last_dump)))
    say("silent peer still receives heartbeats (at least 5 in a second): %s" % ("yes" if beats >= 5 else "no"))
    p.stop()

    # (c)
    port = free_port()
    p = peer_proc(peer_bin, port)
    time.sleep(0.5)
    r = Raw(port)
    deadline = time.monotonic() + 60
    i = 0
    while p.p.poll() is None and time.monotonic() < deadline and i < 3_000_000:
        i += 1
        r.s.sendto(data_pkt(i, b"x"), r.dest)
        if i % 20000 == 0:
            r.pump(0.0)
            time.sleep(0.01)
    wait_for(lambda: p.p.poll() is not None, 3.0)
    text = p.text()
    note("datagrams sent: %d; exit code %s; tail: %r" % (i, p.p.poll(), text[-300:]))
    say("receiver prints 'Confirmations not trimming' and dies: %s"
        % ("yes" if "Confirmations not trimming" in text and p.p.poll() in (1, -6) else "no"))
    say("how it dies: exit(1) runs the destructor of a joinable std::thread -> %s"
        % ("terminate called (SIGABRT)" if p.p.poll() == -6 else "exit status %s" % p.p.poll()))
    p.stop()


run_witness(main)
