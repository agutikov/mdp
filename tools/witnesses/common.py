"""Helpers shared by the finding witnesses (python3, stdlib only).

Witnesses run against the original build (tag mdp-original) and print a few
normalized lines that are compared with expected.txt by run_all.sh. Numbers
that vary from run to run go to stderr; stdout carries only invariants.

The host's loopback may lose datagrams on its own (a netem qdisc on lo has been
observed), so raw sends are retried until the effect is seen.
"""
import os
import re
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))

HDR = struct.Struct("<QIII")  # flags_and_id, msg_size_bytes, block_seq, crc32
SERVICE, DELIVERED, MULTIPART, CONFIRMATION = 0x80, 0x40, 0x20, 0x01
ID_MASK = (1 << 56) - 1
LOOP = "127.0.0.1"

_children = []


def say(msg=""):
    print(msg, flush=True)


def note(msg):
    print(msg, file=sys.stderr, flush=True)


def build(script):
    out = subprocess.run([os.path.join(ROOT, script)], check=True, capture_output=True, text=True)
    return out.stdout.strip().splitlines()[-1]


def original_peer():
    return build("tools/build_original.sh")


def asan_peer():
    return build("tools/witnesses/build_original_asan.sh")


def original_dir():
    return os.path.join(ROOT, "build", "original")


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((LOOP, 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Proc:
    """A child in its own process group, output to a scratch file, killed on exit."""

    def __init__(self, argv, env=None):
        fd, self.path = tempfile.mkstemp(prefix="witness-", suffix=".out")
        self.out = os.fdopen(fd, "w")
        self.p = subprocess.Popen(argv, stdout=self.out, stderr=subprocess.STDOUT,
                                  start_new_session=True, env=env)
        _children.append(self)

    def stop(self, sig=signal.SIGTERM):
        if self.p.poll() is None:
            try:
                os.killpg(self.p.pid, sig)
            except ProcessLookupError:
                pass
            try:
                self.p.wait(3)
            except subprocess.TimeoutExpired:
                os.killpg(self.p.pid, signal.SIGKILL)
                self.p.wait()
        self.out.close()

    def text(self):
        self.out.flush()
        with open(self.path) as f:
            return f.read()

    def rss_kb(self):
        with open("/proc/%d/status" % self.p.pid) as f:
            for line in f:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1])
        return 0


def cleanup():
    for c in _children:
        c.stop(signal.SIGKILL)
        try:
            os.unlink(c.path)
        except OSError:
            pass
    _children.clear()


def asan_line_buffered_env():
    """Line-buffered stdout for an ASan peer: stdbuf's library must come after the
    ASan runtime in LD_PRELOAD. None when the libraries are not where expected."""
    asan = subprocess.run(["g++", "-print-file-name=libasan.so"], capture_output=True, text=True).stdout.strip()
    asan = os.path.realpath(asan)
    sb = "/usr/lib/coreutils/libstdbuf.so"
    if not (os.path.exists(asan) and os.path.exists(sb)):
        return None
    env = dict(os.environ)
    env["LD_PRELOAD"] = asan + ":" + sb
    env["_STDBUF_O"] = "L"
    return env


def peer_proc(binary, listen_port, target_port=None, line_buffered=True, env=None):
    # stdbuf preloads a library and cannot be combined with the AddressSanitizer runtime
    argv = (["stdbuf", "-oL", "-eL"] if line_buffered else []) + [binary, LOOP, str(listen_port)]
    if target_port is not None:
        argv += [LOOP, str(target_port)]
    return Proc(argv, env)


def shim_proc(listen_port, target_port, *extra):
    argv = [sys.executable, os.path.join(ROOT, "tools", "udp_shim.py"),
            "--listen", "%s:%d" % (LOOP, listen_port),
            "--target", "%s:%d" % (LOOP, target_port)] + list(extra)
    return Proc(argv)


def wait_for(cond, timeout, step=0.02):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(step)
    return cond()


# ---- packets of the original wire format ---------------------------------

def data_pkt(msg_id, payload=b"", flags=0, size=None, block=0, crc=0xCCCCCCCC):
    size = len(payload) if size is None else size
    return HDR.pack(((flags << 56) | msg_id) & 0xFFFFFFFFFFFFFFFF, size, block, crc) + payload


def heartbeat_pkt(watermark=0):
    return HDR.pack((SERVICE | CONFIRMATION) << 56, 8, 0, 0xCCCCCCCC) + struct.pack("<Q", watermark)


def parse(pkt):
    """-> dict(flags, id, size, watermark, entries) or None when shorter than a header."""
    if len(pkt) < HDR.size:
        return None
    fid, size, block, crc = HDR.unpack_from(pkt)
    d = {"flags": fid >> 56, "id": fid & ID_MASK, "size": size, "block": block, "crc": crc,
         "raw_fid": fid, "payload": pkt[HDR.size:]}
    if d["flags"] & SERVICE and d["flags"] & CONFIRMATION:
        n = min(size // 8, len(pkt[HDR.size:]) // 8)
        words = struct.unpack_from("<%dQ" % n, pkt, HDR.size) if n else ()
        d["watermark"] = words[0] if words else None
        d["entries"] = [(w >> 56, w & ID_MASK) for w in words[1:]]
    return d


class Raw:
    """A throwaway UDP socket speaking the original wire format to a peer."""

    def __init__(self, dest_port):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind((LOOP, 0))
        self.s.settimeout(0.05)
        self.dest = (LOOP, dest_port)
        self.port = self.s.getsockname()[1]
        self.log = []  # (monotonic time, parsed packet)

    def send(self, pkt):
        self.s.sendto(pkt, self.dest)

    def pump(self, seconds=0.0):
        """Receive for `seconds` (at least one poll); returns packets received."""
        end = time.monotonic() + seconds
        got = 0
        while True:
            try:
                pkt, _ = self.s.recvfrom(65536)
                self.log.append((time.monotonic(), parse(pkt)))
                got += 1
            except socket.timeout:
                if time.monotonic() >= end:
                    return got
            if time.monotonic() >= end:
                return got

    def confirmations_of(self, msg_id):
        return [t for t, p in self.log
                if p and "entries" in p and any(e[1] == msg_id and e[0] & DELIVERED for e in p["entries"])]

    def send_until_confirmed(self, pkt, msg_id, timeout=3.0, resend=0.3):
        """Sends, resending while no confirmation of msg_id has arrived; returns
        (send time, first confirmation time) or None."""
        before = len(self.confirmations_of(msg_id))
        t0 = time.monotonic()
        end = t0 + timeout
        next_send = t0
        while time.monotonic() < end:
            now = time.monotonic()
            if now >= next_send:
                self.send(pkt)
                next_send = now + resend
            self.pump(0.0)
            c = self.confirmations_of(msg_id)
            if len(c) > before:
                return t0, c[before]
        return None


def run_witness(fn):
    """Runs fn(); always kills children; exit status 1 on exception."""
    try:
        fn()
    except Exception as e:  # noqa: BLE001
        import traceback
        traceback.print_exc()
        say("WITNESS ERROR: %s" % e)
        cleanup()
        sys.exit(1)
    finally:
        cleanup()


def source_lines(pattern, relpath="src/mdp/mdp.cc"):
    """Lines (number, text) of the original source matching a regex."""
    out = []
    with open(os.path.join(original_dir(), relpath)) as f:
        for i, line in enumerate(f, 1):
            if re.search(pattern, line):
                out.append((i, line.rstrip()))
    return out


def read_trace(path):
    """Parses a udp_shim --trace file -> list of dicts (dir, kind, action, id, W, ids)."""
    out = []
    with open(path) as f:
        for line in f:
            w = line.split()
            if len(w) < 3:
                continue
            d = {"dir": w[0], "kind": w[1], "action": "PASS", "line": line}
            if w[1] == "confirm":
                d["W"] = int(w[2][2:]) if w[2][2:] != "None" else None
                d["n"] = int(w[3][2:])
                d["action"] = w[4]
                ids = w[5][4:] if len(w) > 5 else ""
                d["ids"] = [int(x) for x in ids.split(",") if x]
            elif w[1] in ("data", "service"):
                d["id"] = int(w[2][3:])
                d["size"] = int(w[3][5:])
                d["action"] = w[5]
            else:
                d["action"] = w[3]
            out.append(d)
    return out


def start_chain(peer_bin, shim_args, seconds, load_to_shim=True):
    """Receiver Y <- shim <- sender X. Returns (X, Y, shim, trace_path); the caller
    waits, then everything is stopped by cleanup()."""
    py, ps, px = free_port(), free_port(), free_port()
    fd, trace = tempfile.mkstemp(prefix="witness-", suffix=".trace")
    os.close(fd)
    y = peer_proc(peer_bin, py)
    shim = shim_proc(ps, py, "--duration", str(seconds), "--trace", trace, *shim_args)
    time.sleep(0.4)
    x = peer_proc(peer_bin, px, ps)
    return x, y, shim, trace
