#!/usr/bin/env python3
"""F-011: a data message with msg_size_bytes = 0 makes the receiver call
memcpy(nullptr, ptr, 0).

The original built with UndefinedBehaviorSanitizer receives zero-size data
datagrams; the report names the memcpy call. The message is otherwise
accepted and confirmed (the run continues; UBSan does not abort).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from common import *  # noqa: E402,F401,F403


def main():
    binary = build("tools/witnesses/build_original_ubsan.sh")
    port = free_port()
    env = dict(os.environ)
    env["UBSAN_OPTIONS"] = "print_stacktrace=1"
    p = peer_proc(binary, port, line_buffered=False, env=env)
    time.sleep(0.5)
    r = Raw(port)
    msg_id = 0x0A0B0C
    confirmed = r.send_until_confirmed(data_pkt(msg_id, b""), msg_id)
    wait_for(lambda: "runtime error" in p.text(), 2.0)
    text = p.text()
    p.stop()
    m = re.search(r"runtime error: (null pointer passed as argument 1, which is declared to never be null)", text)
    frames = [x.group(1) for x in re.finditer(r"#\d+ 0x[0-9a-f]+ in (\w+)", text)]
    note(text[-600:])
    say("UBSan: %s" % (m.group(1) if m else "NO REPORT"))
    say("reported in: %s" % next((f for f in frames if f == "peer_copy_rcvd_data"), "-"))
    say("zero-size datagram confirmed: %s" % ("yes" if confirmed else "no"))


run_witness(main)
