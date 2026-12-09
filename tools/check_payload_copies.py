#!/usr/bin/env python3
"""check_payload_copies.py: the library copies payload bytes in one place.

  tools/check_payload_copies.py [--check]

Every copy of the bytes of a payload in src/mdp goes through copy_payload() of src/mdp/payload_copy.h, which counts it by
kind (statistics `copies`). The check fails on a memcpy, memmove, std::copy, std::ranges::copy or a `buffer` made from bytes
anywhere else in src/mdp, unless the line is listed in ALLOWED with its reason (headers, bitmaps, the kernel's control
data, the packet filter's copies of whole datagrams), and on a listed line that is no longer there.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SRC = os.path.join(ROOT, "src", "mdp")
HOME = "payload_copy.h"

PATTERN = re.compile(r"\bmemcpy\s*\(|\bmemmove\s*\(|\bstd::copy\w*\s*\(|\bstd::ranges::copy\w*\s*\(|\bbuffer\s*\(\s*(std::span<const std::byte>|datagram\b|bytes\b)")

# (file, text the line contains, reason)
ALLOWED = [
    ("wire.cc", "std::memcpy(&", "a number read from or written to a header or a bitmap word: a header is not payload"),
    ("wire.h", "std::memcpy(", "a number read from or written to a header: a header is not payload"),
    ("mtu.cc", "std::memcpy(req.ifr_name", "the name of an interface"),
    ("receiver.cc", "memcpy(ep.data(), hdr->msg_name", "the sender's address of a datagram"),
    ("receiver.cc", "std::memcpy(&length, CMSG_DATA", "the kernel's control data"),
    ("receiver.cc", "buffer(datagram)", "the packet filter's copy of a whole datagram it holds back (test builds)"),
    ("sender.cc", "std::memcpy(CMSG_DATA", "the kernel's control data"),
    ("sender.cc", "std::ranges::copy(h, out.begin())", "the packet filter reads a whole datagram: its header (test builds)"),
    ("sender.cc", "std::memcpy(out.data() + h.size()", "the packet filter reads a whole datagram: its payload (test builds)"),
    ("sender.cc", "buffer(datagram)", "the packet filter's copy of a whole datagram it holds back (test builds)"),
    ("sender.cc", "std::ranges::copy(h.datagram.cspan().first(header.size())", "a datagram the packet filter held back, put back (test builds)"),
    ("sender.cc", "std::ranges::copy(h.datagram.cspan().subspan(header.size(), payload)", "a datagram the packet filter held back, put back (test builds)"),
]


def main():
    bad = []
    used = set()
    for name in sorted(os.listdir(SRC)):
        if not name.endswith((".cc", ".h")) or name == HOME:
            continue
        for number, line in enumerate(open(os.path.join(SRC, name), encoding="utf8"), 1):
            code = line.split("//")[0]
            if not PATTERN.search(code):
                continue
            hit = [i for i, (f, text, _) in enumerate(ALLOWED) if f == name and text in code]
            if hit:
                used.update(hit)
            else:
                bad.append("%s:%d: a copy of payload bytes outside %s: %s" % (name, number, HOME, line.strip()))
    for i, (f, text, _) in enumerate(ALLOWED):
        if i not in used:
            bad.append("%s: the allowed line `%s` is not there any more: take it off the list" % (f, text))
    if bad:
        print("\n".join(bad))
        return 1
    print("check_payload_copies: ok (%d allowed lines)" % len(ALLOWED))
    return 0


if __name__ == "__main__":
    sys.exit(main())
