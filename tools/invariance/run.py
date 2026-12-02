#!/usr/bin/env python3
"""Invariance harness: original build (tag mdp-original) vs the current build,
alone and with a second, idle instance in the same process.

Scenario (loopback, 1:1): receiver Y listens; sender X sends exactly N data
messages of 1024 bytes (the generator's default size) to Y, then only service
packets. N is injected without touching product code: for the original build
tap.c (LD_PRELOAD) writes the library's global `number_of_load_messages` at load
time; the current build has no such global and no traffic generation in the library:
tests/helper_peer (same output as mdp_peer) sends MDP_HELPER_LOAD_MESSAGES
messages of 1024 bytes through the public send(), and can create idle extra
instances (MDP_HELPER_IDLE_INSTANCES). The same tap logs
every datagram handed to sendmmsg and returned by recvmmsg (flags, id, size,
FNV-1a hash of the payload): this is the "wire" record, without a packet
capture (which would need privileges).

A host loopback may lose datagrams (a netem qdisc has been observed on `lo`)
and Y's socket buffer may overflow, so neither the count nor the identity of
received messages is compared. Compared, per run and then across builds:

  exact (must be identical in every run of both builds)
    - X sent every id 1..N exactly once as data; all data payloads identical to
      the generator's (hash set, size set), flags of X's data are {0x00}
    - flag sets on the wire: X sends {0x00, 0x81}, Y sends {0x81}
    - Y received only ids sent by X, each at most once, with the generator's
      payload hash and size 1024 (the hash of what was received equals the hash
      of what was sent, per id)
    - final counters after convergence (peer lines printed by each side):
        X.ccmid == highest data id Y received      (X learned the confirmations)
        Y.pccmid == X.ccmid                        (Y learned X's watermark)
        X.pccmid == 0 and Y.ccmid == 0             (Y sent no data)
  tolerance (loss-robust)
    - lost data messages (sent - received) <= LOSS_TOLERANCE * N
    - the highest received id >= N - LOSS_TOLERANCE * N

"Convergence" = the relations above hold on the values the peers print; the
harness waits for it (confirmations are repeated with backoff by the library),
then waits for two more prints and requires the relations still hold.

Usage: tools/invariance/run.py [--count N] [--repeat R] [--quiet-ok]
Exit status 0 when every run of both builds meets all conditions and the exact
summaries of the two builds are equal.
"""
import argparse
import os
import re
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LOOP = "127.0.0.1"
LOSS_TOLERANCE = 0.05
GENERATOR_PAYLOAD = b"\xab" * 1024


def fnv(data):
    h = 1469598103934665603
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return "%016x" % h


EXPECTED_HASH = fnv(GENERATOR_PAYLOAD)


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((LOOP, 0))
    p = s.getsockname()[1]
    s.close()
    return p


def build_tap(workdir):
    so = os.path.join(workdir, "tap.so")
    subprocess.run(["gcc", "-O1", "-shared", "-fPIC", "-o", so,
                    os.path.join(ROOT, "tools", "invariance", "tap.c"), "-ldl"], check=True)
    return so


def read_tap(path):
    rows = []
    try:
        f = open(path)
    except FileNotFoundError:  # the peer has not started yet
        return rows
    with f:
        for line in f:
            w = line.split()
            if len(w) == 6:  # a partially written last line is ignored
                rows.append((w[0], int(w[1], 16), int(w[2]), int(w[3]), int(w[4]), w[5]))
    return rows


PEER = re.compile(r"peer \d+ \S+: ccmid=(\d+) pccmid=(\d+)")


def last_peer(path):
    last = None
    with open(path) as f:
        for line in f:
            m = PEER.match(line)
            if m:
                last = (int(m.group(1)), int(m.group(2)))
    return last


def peer_lines(path):
    with open(path) as f:
        return sum(1 for line in f if PEER.match(line))


def run_once(peer, tap_so, count, workdir, mode):
    py, px = free_port(), free_port()
    ytap, xtap = os.path.join(workdir, "y.tap"), os.path.join(workdir, "x.tap")
    yout, xout = os.path.join(workdir, "y.out"), os.path.join(workdir, "x.out")
    env = dict(os.environ, LD_PRELOAD=tap_so)
    procs = []

    def start(argv, tap, out, extra):
        fo = open(out, "w")
        p = subprocess.Popen(["stdbuf", "-oL", "-eL"] + argv, stdout=fo, stderr=subprocess.STDOUT,
                             env=dict(env, MDP_TAP_OUT=tap, **extra), start_new_session=True)
        procs.append(p)
        return p

    try:
        # mode: "tap" (original: tap sets the global), "helper" (count via config),
        # "helper2" (as helper, plus one idle extra instance in each process)
        idle = {"MDP_HELPER_IDLE_INSTANCES": "1"} if mode == "helper2" else {}
        if mode == "noretx":  # retransmission disabled on both sides
            idle["MDP_HELPER_CONFIG"] = "retransmission_retry_limit=0"
        if mode != "tap":
            idle["MDP_TAP_BE"] = "1"  # the current build writes network byte order
        load = {"MDP_TAP_LOAD_MESSAGES": str(count)} if mode == "tap" else {"MDP_HELPER_LOAD_MESSAGES": str(count)}
        start([peer, LOOP, str(py)], ytap, yout, idle)
        time.sleep(0.5)
        start([peer, LOOP, str(px), LOOP, str(py)], xtap, xout, dict(idle, **load))

        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:  # X has sent the last data id
            if any(r[0] == "S" and r[2] == count for r in read_tap(xtap)):
                break
            time.sleep(0.1)
        else:
            raise RuntimeError("sender did not send id %d" % count)

        def state():
            yr = [r for r in read_tap(ytap) if r[0] == "R" and not r[1] & 0x80]
            maxrecv = max((r[2] for r in yr), default=0)
            xp, yp = last_peer(xout), last_peer(yout)
            ok = bool(xp and yp and xp[0] == maxrecv and yp[1] == xp[0] and xp[1] == 0 and yp[0] == 0)
            return ok, maxrecv, xp, yp

        deadline = time.monotonic() + 40
        converged = False
        while time.monotonic() < deadline:
            if state()[0]:
                converged = True
                break
            time.sleep(0.25)
        if converged:  # two more prints on each side, relations must still hold
            n = min(peer_lines(xout), peer_lines(yout)) + 2
            end = time.monotonic() + 6
            while time.monotonic() < end and min(peer_lines(xout), peer_lines(yout)) < n:
                time.sleep(0.1)
        ok, maxrecv, xp, yp = state()
    finally:
        for p in procs:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
    return summarize(read_tap(xtap), read_tap(ytap), count, ok, maxrecv, xp, yp)


def summarize(xrows, yrows, count, converged, maxrecv, xp, yp):
    problems = []
    xs_data = [r for r in xrows if r[0] == "S" and not r[1] & 0x80]
    ys_data = [r for r in yrows if r[0] == "R" and not r[1] & 0x80]
    sent_ids = [r[2] for r in xs_data]
    if sorted(sent_ids) != list(range(1, count + 1)):
        problems.append("X did not send ids 1..N exactly once (%d sent)" % len(sent_ids))
    if {(r[1], r[3], r[4], r[5]) for r in xs_data} != {(0, 1024, 1044, EXPECTED_HASH)}:
        problems.append("X data differ from generator output")
    recv_ids = [r[2] for r in ys_data]
    if len(recv_ids) != len(set(recv_ids)):
        problems.append("Y received a data id twice")
    if not set(recv_ids) <= set(sent_ids):
        problems.append("Y received an id X did not send")
    if {(r[1], r[3], r[4], r[5]) for r in ys_data} - {(0, 1024, 1044, EXPECTED_HASH)}:
        problems.append("Y received payload differing from what X sent")
    lost = count - len(set(recv_ids))
    if lost > LOSS_TOLERANCE * count:
        problems.append("lost %d of %d (> %.0f%%)" % (lost, count, LOSS_TOLERANCE * 100))
    if maxrecv < count - LOSS_TOLERANCE * count:
        problems.append("highest received id %d far below N" % maxrecv)
    xflags = {r[1] for r in xrows if r[0] == "S"}
    yflags = {r[1] for r in yrows if r[0] == "S"}
    if xflags != {0x00, 0x81}:
        problems.append("X sent flags %s" % sorted(hex(f) for f in xflags))
    if yflags != {0x81}:
        problems.append("Y sent flags %s" % sorted(hex(f) for f in yflags))
    if not converged:
        problems.append("counters did not converge: X=%s Y=%s highest received=%d" % (xp, yp, maxrecv))
    exact = (tuple(problems), tuple(sorted(hex(f) for f in xflags)), tuple(sorted(hex(f) for f in yflags)),
             "X.ccmid==maxrecv,Y.pccmid==X.ccmid,X.pccmid==0,Y.ccmid==0" if converged else "diverged")
    return {"exact": exact, "problems": problems, "lost": lost, "maxrecv": maxrecv, "X": xp, "Y": yp,
            "sent": len(sent_ids), "received": len(recv_ids)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=2000)
    ap.add_argument("--repeat", type=int, default=3)
    a = ap.parse_args()
    orig = subprocess.run([os.path.join(ROOT, "tools", "build_original.sh")], check=True,
                          capture_output=True, text=True).stdout.strip().splitlines()[-1]
    subprocess.run(["ninja", "-C", os.path.join(ROOT, "build")], check=True, capture_output=True)
    new = os.path.join(ROOT, "build", "tests", "helper_peer")
    builds = [("original", orig, "tap"), ("refactored", new, "helper"), ("refactored+idle", new, "helper2"),
              ("no-retransmission", new, "noretx")]
    bad = False
    exacts = {}
    with tempfile.TemporaryDirectory(prefix="invariance-") as wd:
        tap = build_tap(wd)
        for rep in range(a.repeat):
            for name, peer, mode in (builds if rep % 2 == 0 else builds[::-1]):
                r = run_once(peer, tap, a.count, wd, mode)
                print("%-15s run %d: sent=%d received=%d lost=%d highest=%d X(ccmid,pccmid)=%s Y=%s %s"
                      % (name, rep + 1, r["sent"], r["received"], r["lost"], r["maxrecv"], r["X"], r["Y"],
                         "OK" if not r["problems"] else "PROBLEMS: " + "; ".join(r["problems"])), flush=True)
                bad |= bool(r["problems"])
                exacts.setdefault(name, set()).add(r["exact"])
    for name in ("refactored", "refactored+idle", "no-retransmission"):
        if exacts["original"] != exacts[name]:
            print("exact summaries differ: original %s vs %s %s" % (exacts["original"], name, exacts[name]))
            bad = True
    print("invariance: %s" % ("DISAGREE" if bad else "original, refactored, refactored with an idle second instance and refactored without retransmission agree"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
