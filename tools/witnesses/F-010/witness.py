#!/usr/bin/env python3
"""F-010: confirmation bookkeeping quirks (probes).

(a) A duplicate data datagram: the suspicion in the finding was that it is
    confirmed only once. Probe: send id 5, wait for its confirmation, resend id 5
    at once and see whether a second confirmation follows sooner than the
    first retransmission could (200 ms after the first send).
(b) Empty / full batch boundaries of the confirmation queue (undefined
    behaviour on an empty queue): original built with AddressSanitizer and
    libstdc++ assertions (_GLIBCXX_ASSERTIONS makes back()/front() on an empty
    container abort) takes 4 s of full-rate 1:1 traffic plus 5000 raw data
    datagrams from one peer (several full 1270-entry batches); it must not abort.
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    port = free_port()
    p = peer_proc(original_peer(), port)
    time.sleep(0.5)
    r = Raw(port)
    for attempt in range(5):
        msg = 5 + 100 * attempt
        res = r.send_until_confirmed(data_pkt(msg, b"dup"), msg)
        if not res:
            continue
        t_first = res[1]
        r.send(data_pkt(msg, b"dup"))
        deadline = time.monotonic() + 0.15
        while time.monotonic() < deadline:
            r.pump(0.01)
        later = [t for t in r.confirmations_of(msg) if t > t_first]
        fast = [t - t_first for t in later if t - t_first < 0.15]
        note("attempt %d: confirmations after the first: %s" % (attempt, [round(x * 1000) for x in
                                                                          [t - t_first for t in later]]))
        if fast:
            break
    p.stop()
    say("duplicate data datagram confirmed again within 150 ms (first-confirmation path): %s"
        % ("yes" if fast else "no"))

    asan = asan_peer()
    py, px = free_port(), free_port()
    env = asan_line_buffered_env()
    y = peer_proc(asan, py, line_buffered=False, env=env)
    time.sleep(0.5)
    x = peer_proc(asan, px, py, line_buffered=False, env=env)
    r2 = Raw(py)
    for i in range(1, 5001):
        r2.send(data_pkt(i, b"x" * 8))
        if i % 500 == 0:
            r2.pump(0.02)
    time.sleep(4.0)
    both_alive = y.p.poll() is None and x.p.poll() is None
    text = x.text() + y.text()
    sent = [l for l in x.text().splitlines() if l.startswith("send:")]
    got = [l for l in y.text().splitlines() if l.startswith("send:")]
    note("sender: " + (sent[-1][:60] if sent else "-") + " | receiver: " + (got[-1][-60:] if got else "-"))
    note("receiver data line: " + ([l for l in y.text().splitlines() if "data:" in l] or ["-"])[-1][-60:])
    x.stop()
    y.stop()
    say("assertion/ASan build survived full-rate traffic and 5000 raw data datagrams: %s"
        % ("yes" if both_alive and "ERROR" not in text and "Assertion" not in text else "NO"))


run_witness(main)
