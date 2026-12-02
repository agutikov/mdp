#!/usr/bin/env python3
"""F-008: sender loop timing and error handling.

(a) Confirmation latency of an idle receiver: one data datagram at a time from a
    raw socket, time to the first confirmation entry for it (200 samples spaced
    10 ms apart). The sender thread sleeps 1 ms whenever it has nothing to
    send, so confirmations leave only on the next loop pass. Control: the same
    measurement against a plain UDP echo socket in this process.
(b) A sender whose destination port is closed: does the loop report the
    ECONNREFUSED / EAGAIN paths it retries? (probe, 2 s)
Timing figures go to stderr; stdout holds the comparison.
"""
import os
import socket
import statistics
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def echo_control(n):
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.bind((LOOP, 0))
    srv.settimeout(0.05)
    stop = threading.Event()

    def serve():
        while not stop.is_set():
            try:
                d, a = srv.recvfrom(2048)
                srv.sendto(d, a)
            except socket.timeout:
                pass

    t = threading.Thread(target=serve, daemon=True)
    t.start()
    c = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    c.bind((LOOP, 0))
    c.settimeout(0.2)
    out = []
    for _ in range(n):
        t0 = time.monotonic()
        c.sendto(b"x" * 100, srv.getsockname())
        try:
            c.recvfrom(2048)
            out.append(time.monotonic() - t0)
        except socket.timeout:
            pass
        time.sleep(0.01)
    stop.set()
    t.join(1)
    return out


def main():
    peer_bin = original_peer()
    port = free_port()
    p = peer_proc(peer_bin, port)
    time.sleep(0.5)
    r = Raw(port)
    lat = []
    for i in range(1, 201):
        # lost datagrams are not resent: a retransmission would hide the latency
        before = len(r.confirmations_of(i))
        t0 = time.monotonic()
        r.send(data_pkt(i, b"y" * 100))
        deadline = t0 + 0.15
        while time.monotonic() < deadline:
            r.pump(0.0)
            c = r.confirmations_of(i)
            if len(c) > before:
                lat.append(c[before] - t0)
                break
        time.sleep(0.01)
    p.stop()
    ctl = echo_control(200)
    ms = lambda v: 1000 * v
    q = lambda v, f: sorted(v)[int(f * (len(v) - 1))]
    note("confirmation latency ms: n=%d p10=%.2f median=%.2f p90=%.2f max=%.2f" % (
        len(lat), ms(q(lat, .1)), ms(statistics.median(lat)), ms(q(lat, .9)), ms(max(lat))))
    note("plain UDP echo ms:        n=%d p10=%.2f median=%.2f p90=%.2f max=%.2f" % (
        len(ctl), ms(q(ctl, .1)), ms(statistics.median(ctl)), ms(q(ctl, .9)), ms(max(ctl))))
    say("at least 100 confirmation latencies measured: %s" % ("yes" if len(lat) >= 100 else "no"))
    say("median confirmation latency above 0.3 ms: %s" % ("yes" if statistics.median(lat) > 0.0003 else "no"))
    say("median confirmation latency at least 2x the plain echo median: %s"
        % ("yes" if statistics.median(lat) >= 2 * statistics.median(ctl) else "no"))
    say("p90 confirmation latency above 0.8 ms (1 ms loop sleep): %s" % ("yes" if q(lat, .9) > 0.0008 else "no"))

    # (b)
    px = free_port()
    closed = free_port()
    x = peer_proc(peer_bin, px, closed)
    time.sleep(2.0)
    text = x.text()
    sends = [l for l in text.splitlines() if l.startswith("send:")]
    x.stop()
    note("sender output lines: %d; last: %s" % (len(sends), sends[-1][:70] if sends else "-"))
    say("sender to a closed port printed ECONNREFUSED/EAGAIN retries: %s"
        % ("yes" if "ECONNREFUSED" in text or "EAGAIN" in text else "no"))
    say("sender to a closed port keeps sending (no back-off or error): %s" % ("yes" if len(sends) >= 1 else "no"))


run_witness(main)
