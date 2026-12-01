#!/usr/bin/env python3
"""F-005: sizes from the wire are not checked against the datagram length.

(a), (b): original built with AddressSanitizer receives one crafted datagram:
  (a) data message, msg_size_bytes = 16 MiB, 100 bytes sent;
  (b) confirmation message, msg_size_bytes = 0xFFFFFFF0, two words sent.
(c): ordinary original build; a datagram shorter than the 20-byte header is
  processed with the remaining header bytes of the previous datagram.
"""
import os
import re
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def asan_case(binary, name, pkt):
    port = free_port()
    p = peer_proc(binary, port, line_buffered=False)
    time.sleep(0.5)
    r = Raw(port)
    for _ in range(10):
        r.send(pkt)
        if wait_for(lambda: p.p.poll() is not None, 0.2):
            break
    wait_for(lambda: p.p.poll() is not None, 2.0)
    text = p.text()
    p.stop()
    err = re.search(r"ERROR: AddressSanitizer: (\S+)", text)
    rd = re.search(r"(READ|WRITE) of size (\d+)", text)
    frames = [m.group(1) for m in re.finditer(r"#\d+ 0x[0-9a-f]+ in (\w+)", text)]
    note("%s: %s ; %s" % (name, err.group(0) if err else None, rd.group(0) if rd else None))
    say("(%s) AddressSanitizer: %s %s in %s" % (
        name, err.group(1) if err else "NO REPORT", rd.group(1) if rd else "-",
        next((f for f in frames if f in ("peer_copy_rcvd_data", "peer_consume_confirmations")), "-")))
    say("(%s) peer aborted: %s" % (name, "yes" if p.p.returncode not in (None, 0) else "no"))


def main():
    asan = asan_peer()
    asan_case(asan, "a", data_pkt(1, b"A" * 100, size=0x01000000))
    asan_case(asan, "b", HDR.pack((SERVICE | CONFIRMATION) << 56, 0xFFFFFFF0, 0, 0)
              + struct.pack("<Q", 0) + struct.pack("<Q", (DELIVERED << 56) | 5))

    port = free_port()
    p = peer_proc(original_peer(), port)
    time.sleep(0.5)
    r = Raw(port)
    first = 0x0102030405
    ok = r.send_until_confirmed(data_pkt(first, b"abcd"), first)
    say("(c) well-formed datagram, id %#x: confirmed: %s" % (first, "yes" if ok else "no"))
    stale = (first & ~0xFF) | 0xFF
    ok = r.send_until_confirmed(b"\xff", stale)
    say("(c) 1-byte datagram: confirmed as id %#x built from the previous header: %s" % (stale, "yes" if ok else "no"))


run_witness(main)
