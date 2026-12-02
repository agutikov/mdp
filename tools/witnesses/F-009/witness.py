#!/usr/bin/env python3
"""F-009: wire format.

A sender's datagrams are captured on a plain UDP socket and decoded; a receiver
is probed with a datagram carrying an arbitrary crc32 field.
"""
import os
import socket
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    peer_bin = original_peer()
    sink = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sink.bind((LOOP, 0))
    sink.settimeout(0.2)
    x = peer_proc(peer_bin, free_port(), sink.getsockname()[1])
    pkts = []
    end = time.monotonic() + 1.0
    while time.monotonic() < end and len(pkts) < 2000:
        try:
            pkts.append(sink.recvfrom(4096)[0])
        except socket.timeout:
            pass
    x.stop()
    data = [p for p in pkts if p[7] & SERVICE == 0]
    first = min(data, key=lambda p: struct.unpack_from("<Q", p)[0])
    fid = struct.unpack_from("<Q", first)[0]
    note("captured %d datagrams; lowest id %d; header hex %s" % (len(pkts), fid, first[:20].hex()))
    say("captured datagrams: %s" % ("yes" if len(data) > 100 else "no"))
    say("header length (datagram length - payload size field): %s"
        % ", ".join(str(x) for x in sorted({len(p) - struct.unpack_from("<I", p, 8)[0] for p in data})))
    say("id field stored little-endian (first 8 bytes == pack('<Q', id)): %s"
        % ("yes" if first[:8] == struct.pack("<Q", fid) else "no"))
    say("crc32 field values on the wire: %s"
        % ", ".join(sorted({"%#010x" % struct.unpack_from("<I", p, 16)[0] for p in data})))
    say("magic or version byte: none (flags occupy the top byte of the id word; bits seen: %s)"
        % ", ".join(sorted({"%#04x" % p[7] for p in pkts})))

    port = free_port()
    p = peer_proc(peer_bin, port)
    time.sleep(0.5)
    r = Raw(port)
    ok = r.send_until_confirmed(data_pkt(9, b"zzzz", crc=0x12345678), 9)
    say("datagram with crc32 = 0x12345678 (not a checksum of anything): accepted and confirmed: %s" % ("yes" if ok else "no"))
    p.stop()
    mx = source_lines(r"MDP_MSG_ID_MAX")
    say("source lines using the id-space limit: %d (the definition only)" % len(mx))
    sf = source_lines(r"set_flags")
    say("set_flags: %s" % "; ".join("%d: %s" % (n, l.strip()) for n, l in sf[:1]))


run_witness(main)
