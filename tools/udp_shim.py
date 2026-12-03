#!/usr/bin/env python3
"""UDP forwarder with seeded packet loss, for loopback tests without root.

Topology: client --> shim(listen) --> target, and target --> shim --> client.
The client sends to the shim's listen address; the shim forwards from its own
socket to the target, so the target replies to the shim, which relays the
reply to the client. The client is the first source that is not the target.

  fwd = client -> target       rev = target -> client

Each direction has its own drop probability and its own random generator
(seed, seed + 1), so the set of dropped packets of one direction depends only
on the seed and the packet's index in that direction.

Optional MDP awareness (--trace FILE): one line per packet with the header
fields of the original wire format (20-byte little-endian header:
flags_and_id u64, msg_size_bytes u32, block_seq u32, crc32 u32) and, for
confirmation packets, the confirmation entries. --strip-confirm-ids removes
confirmation entries of the given message ids from rev packets (the header
size field is rewritten; the watermark word is kept).

  tools/udp_shim.py --listen 127.0.0.1:9000 --target 127.0.0.1:9001 \
      --drop-fwd 0.1 --seed 1 --duration 5 --summary summary.json
  tools/udp_shim.py --selftest      # invariance check; used by the gate
"""
import argparse
import json
import random
import signal
import socket
import struct
import sys
import threading
import time

HDR = struct.Struct("<QIII")  # flags_and_id, msg_size_bytes, block_seq, crc32
FLAG_SERVICE = 0x80
FLAG_CONFIRMATION = 0x01
ID_MASK = (1 << 56) - 1


def parse_addr(s):
    host, port = s.rsplit(":", 1)
    return (host, int(port))


def decide_drops(seed, probability, count):
    """Indices (0-based, within one direction) dropped for this seed."""
    rng = random.Random(seed)
    return [i for i in range(count) if rng.random() < probability]


def parse_mdp(pkt):
    """Returns None for a datagram shorter than the header, else a dict."""
    if len(pkt) < HDR.size:
        return None
    fid, size, block, crc = HDR.unpack_from(pkt)
    flags = fid >> 56
    d = {"flags": flags, "id": fid & ID_MASK, "size": size, "kind": "data"}
    if flags & FLAG_SERVICE:
        d["kind"] = "service"
        if flags & FLAG_CONFIRMATION:
            d["kind"] = "confirm"
            words = (len(pkt) - HDR.size) // 8
            n = min(size // 8, words)
            if n >= 1:
                vals = struct.unpack_from("<%dQ" % n, pkt, HDR.size)
                d["watermark"] = vals[0]
                d["entries"] = vals[1:]
    return d


def strip_entries(pkt, info, ids):
    entries = info.get("entries")
    if not entries:
        return pkt, 0
    kept = [e for e in entries if (e & ID_MASK) not in ids]
    removed = len(entries) - len(kept)
    if removed == 0:
        return pkt, 0
    fid, _size, block, crc = HDR.unpack_from(pkt)
    words = [info["watermark"]] + kept
    out = HDR.pack(fid, 8 * len(words), block, crc) + struct.pack("<%dQ" % len(words), *words)
    return out, removed


class Shim:
    def __init__(self, listen, target, drop_fwd=0.0, drop_rev=0.0, seed=0,
                 trace=None, strip_ids=()):
        self.target = target
        self.client = None
        self.drop = {"fwd": drop_fwd, "rev": drop_rev}
        self.rng = {"fwd": random.Random(seed), "rev": random.Random(seed + 1)}
        self.strip_ids = set(strip_ids)
        self.trace = open(trace, "w", buffering=1 << 20) if trace else None
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 << 20)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 8 << 20)
        self.sock.bind(listen)
        self.sock.settimeout(0.1)
        self.address = self.sock.getsockname()
        self.count = {k: 0 for k in
                      ("rx_fwd", "rx_rev", "dropped_fwd", "dropped_rev",
                       "sent_fwd", "sent_rev", "stripped_entries", "stray")}

    def _log(self, direction, info, pkt, action, extra=""):
        if self.trace is None:
            return
        if info is None:
            self.trace.write("%s short %d %s\n" % (direction, len(pkt), action))
        elif info["kind"] == "confirm":
            self.trace.write("%s confirm W=%s n=%d %s ids=%s%s\n" % (
                direction, info.get("watermark"), len(info.get("entries", ())), action,
                ",".join(str(e & ID_MASK) for e in info.get("entries", ())), extra))
        else:
            self.trace.write("%s %s id=%d size=%d flags=%d %s\n" % (
                direction, info["kind"], info["id"], info["size"], info["flags"], action))

    def serve(self, stop, duration=None):
        end = None if duration is None else time.monotonic() + duration
        while not stop.is_set() and (end is None or time.monotonic() < end):
            try:
                pkt, src = self.sock.recvfrom(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if src == self.target:
                direction, dest = "rev", self.client
                if dest is None:
                    self.count["stray"] += 1
                    continue
            else:
                if self.client is None:
                    self.client = src
                if src != self.client:
                    self.count["stray"] += 1
                    continue
                direction, dest = "fwd", self.target
            self.count["rx_" + direction] += 1
            info = parse_mdp(pkt) if self.trace or (direction == "rev" and self.strip_ids) else None
            p = self.drop[direction]
            # one draw per packet, drop or not, so the sequence is index-stable
            if self.rng[direction].random() < p:
                self.count["dropped_" + direction] += 1
                self._log(direction, info, pkt, "DROP")
                continue
            extra = ""
            if direction == "rev" and self.strip_ids and info and info["kind"] == "confirm":
                pkt, removed = strip_entries(pkt, info, self.strip_ids)
                self.count["stripped_entries"] += removed
                if removed:
                    extra = " stripped=%d" % removed
            self._log(direction, info, pkt, "PASS", extra)
            self.sock.sendto(pkt, dest)
            self.count["sent_" + direction] += 1
        if self.trace:
            self.trace.close()
        self.sock.close()
        return dict(self.count)


def selftest():
    """Invariance: with drop probability 0 the shim changes nothing; the drop
    decision is a pure function of the seed. Stop-and-wait, so deterministic."""
    assert decide_drops(7, 0.0, 10000) == []
    assert decide_drops(7, 1.0, 100) == list(range(100))
    a, b = decide_drops(42, 0.3, 5000), decide_drops(42, 0.3, 5000)
    assert a == b and 1000 < len(a) < 2000, len(a)
    assert a != decide_drops(43, 0.3, 5000)

    # Every hop is retried until a datagram with this round's sequence number
    # arrives (a short socket timeout on a loaded host can expire before the
    # forwarding thread is scheduled; this is the only reason for the retry,
    # the loopback itself loses nothing); what is asserted is that the shim
    # forwarded every datagram it received, unchanged, and dropped none.
    target = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    target.bind(("127.0.0.1", 0))
    target.settimeout(0.05)
    client = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    client.bind(("127.0.0.1", 0))
    client.settimeout(0.05)
    shim = Shim(("127.0.0.1", 0), target.getsockname(), 0.0, 0.0, seed=1)
    stop = threading.Event()
    result = {}
    t = threading.Thread(target=lambda: result.update(shim.serve(stop)), daemon=True)
    t.start()

    def hop(sender, receiver, dest, payload, seq):
        """Send until received; returns (payload, source) of the first copy
        carrying this sequence number."""
        for _ in range(200):
            sender.sendto(payload, dest)
            for _ in range(3):
                try:
                    got, src = receiver.recvfrom(65536)
                except socket.timeout:
                    break
                if got[:4] == payload[:4]:
                    return got, src
        raise AssertionError("datagram %d lost 200 times" % seq)

    try:
        rng = random.Random(5)
        n = 300
        for i in range(n):
            seq = struct.pack("<I", i)
            out = seq + bytes(rng.randrange(256) for _ in range(rng.randrange(0, 1400)))
            got, src = hop(client, target, shim.address, out, i)
            assert got == out, "fwd payload changed at %d" % i
            assert src == shim.address
            back = seq + bytes(reversed(out[4:]))
            got, _ = hop(target, client, src, back, i)
            assert got == back, "rev payload changed at %d" % i
    finally:
        stop.set()
        t.join(2)
    c = shim.count
    assert c["rx_fwd"] == c["sent_fwd"] >= n, c
    assert c["rx_rev"] == c["sent_rev"] >= n, c
    assert c["dropped_fwd"] == c["dropped_rev"] == c["stray"] == 0, c
    print("udp_shim selftest: ok (p=0: every datagram received was forwarded unchanged; "
          "%d round trips)" % n)


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--listen")
    ap.add_argument("--target")
    ap.add_argument("--drop-fwd", type=float, default=0.0)
    ap.add_argument("--drop-rev", type=float, default=0.0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--duration", type=float, default=10.0)
    ap.add_argument("--trace")
    ap.add_argument("--strip-confirm-ids", default="")
    ap.add_argument("--summary")
    ap.add_argument("--ready-file", help="written once the socket is bound")
    return ap


def main():
    ap = parser()
    a = ap.parse_args()
    if a.selftest:
        selftest()
        return
    if not (a.listen and a.target):
        ap.error("--listen and --target are required")
    ids = [int(x) for x in a.strip_confirm_ids.split(",") if x]
    shim = Shim(parse_addr(a.listen), parse_addr(a.target), a.drop_fwd, a.drop_rev,
                a.seed, a.trace, ids)
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    signal.signal(signal.SIGINT, lambda *_: stop.set())
    if a.ready_file:
        open(a.ready_file, "w").write("ready\n")
    result = shim.serve(stop, a.duration)
    text = json.dumps(result, sort_keys=True)
    if a.summary:
        open(a.summary, "w").write(text + "\n")
    else:
        print(text)


if __name__ == "__main__":
    sys.exit(main())
