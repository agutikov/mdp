#!/usr/bin/env python3
"""F-004: only single-packet messages.

Receive side: a datagram flagged MULTIPART with block number 7 is confirmed as a
complete message of its own (the flag and block number are never read). Send
side: the only way to build a message refuses sizes above the 1024-byte payload
limit; the sizes and flag appear in the source only where defined or set to 0.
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
    ok = r.send_until_confirmed(data_pkt(100, b"B" * 64, flags=MULTIPART, block=7), 100)
    say("datagram flagged MULTIPART, block 7: confirmed as a complete message: %s" % ("yes" if ok else "no"))
    p.stop()
    mp = source_lines(r"MDP_MSG_FLAG_MULTIPART")
    say("source lines naming the MULTIPART flag: %s" % "; ".join("%d: %s" % (n, l.strip()) for n, l in mp))
    blk = source_lines(r"multipart_msg_block_seq_num")
    say("source lines naming the block number: %d (two declarations, two stores of 0, no reads)" % len(blk))
    for n, l in blk:
        note("%d: %s" % (n, l.strip()))
    lim = source_lines(r"size > sstate\.payload_max_size")
    say("size limit in the only message builder: %s" % "; ".join("%d: %s" % (n, l.strip()) for n, l in lim))
    note("(not implemented comments: %s)" % "; ".join(str(n) for n, _ in source_lines(r"not implemented|Not implemented")))


run_witness(main)
