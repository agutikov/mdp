#!/usr/bin/env python3
"""baseline.py KIND --out DIR [flags]: one run of a baseline pair on loopback, written as a run record.

  KIND  udp_mmsg | tcp_framed | iperf_tcp | iperf_udp

Starts the receiver (server) and the sender (client) of the baseline, attaches the collectors of tools/collect to both,
and writes DIR/run.json and DIR/series.csv: the same record `tools/collect/run_collected.py` writes for mdp_peer, checked
by tools/validate_run.py, so that the verdicts of the run and everything that reads a record treat a baseline like mdp_peer.
The verdicts are judged by `mdp_peer --evaluate` (the one place the rules are written): give it with --peer or MDP_PEER.

  --count N  --size S  --duration T  --pattern uni|reqresp  --outstanding N  --profile iops|bulk  --rate R   the load
  --sender-args "..."  --receiver-args "..."                  flags added to one side of udp_mmsg / tcp_framed
  --bench-dir DIR                                             where udp_mmsg and tcp_framed are (a meson build directory's tools/bench)
  --build-dir DIR                                             the build the fingerprint describes

iperf2 that is not installed is reported as `unavailable (reason)` with exit status 3 and nothing is written.
Exit status: 0 the run is written and every verdict passed or was not judged, 1 a verdict failed (the record is written),
2 the run or the record is broken, 3 unavailable.
"""
import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools", "collect"))
import collect  # noqa: E402
import fingerprint  # noqa: E402
import iperf  # noqa: E402
import kernelnet  # noqa: E402
import run_record  # noqa: E402
import validate_run  # noqa: E402

LOCAL = "127.0.0.1"
NATIVE = ("udp_mmsg", "tcp_framed")


class Proc:
    """A native baseline process with its output files and its collectors."""

    def __init__(self, exe, work, name, args, perf=True):
        self.name = name
        self.base = os.path.join(work, name)
        self.json, self.csv, self.verdicts = self.base + ".json", self.base + ".csv", self.base + ".verdicts.json"
        # --hold: the process waits at the end, alive, until its standard input closes, so that the collectors take their last
        # sample of a process that has its final memory and CPU (the verdicts compare them with the process's own readings)
        cmd = [exe, "--hold", "--json", self.json, "--csv", self.csv, "--verdicts", self.verdicts] + args
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.attached = collect.Attached(self.p.pid, perf=perf)
        self.port = None
        self.out = ""

    def wait_listening(self):
        line = self.p.stdout.readline()
        self.out += line
        m = re.search(r"listening on \S+:(\d+)", line)
        if not m:
            raise RuntimeError("%s: no listening line: %r" % (self.name, line))
        self.port = int(m.group(1))

    def wait_holding(self):
        """Reads the process's output until it says it holds (its outputs are written), or ends."""
        for line in self.p.stdout:
            self.out += line
            if line.strip() == "holding":
                self.holding = True
                break

    def release(self, timeout=300):
        """The collectors take their last sample of the live process; then it exits."""
        if getattr(self, "holding", False):
            self.attached.sampler.stop()
        self.p.stdin.close()
        out, _ = self.p.communicate(timeout=timeout)
        self.out += out or ""
        return self.p.returncode

    def entry(self, doc):
        return {"name": self.name, "json": self.json, "csv": self.csv, "verdicts": self.verdicts, "collectors": doc}

    def document(self, host):
        with open(self.json) as f:
            summary = json.load(f)
        with open(self.csv) as f:
            rows = list(__import__("csv").DictReader(f))
        return summary, self.attached.finish(summary, rows, host)


def native_args(a):
    args = ["--pattern", a.pattern, "--profile", a.profile]
    if a.size:
        args += ["--size", a.size]
    if a.outstanding:
        args += ["--outstanding", str(a.outstanding)]
    return args


def run_native(kind, a, work, exe):
    window = kernelnet.HostWindow()
    window.start()
    common = ["--quiet"] if False else []
    rx = Proc(exe, work, "receiver", ["--listen", LOCAL + ":0", "--expect-sources", "1"] + native_args(a) + shlex.split(a.receiver_args))
    rx.wait_listening()
    load = []
    if a.count:
        load += ["--count", str(a.count)]
    if a.duration:
        load += ["--duration", a.duration]
    if a.rate:
        load += ["--rate", str(a.rate)]
    tx = Proc(exe, work, "sender", ["--listen", LOCAL + ":0", "--dest", "%s:%d" % (LOCAL, rx.port)] + native_args(a) + load
              + shlex.split(a.sender_args))
    tx.wait_listening() if kind == "udp_mmsg" else None
    tx.wait_holding()
    rx.wait_holding()
    codes = [tx.release(), rx.release()]
    host = window.stop()
    results = [(p,) + p.document(host) for p in (tx, rx)]
    return results, codes, {}


def run_iperf_pair(kind, a, work, peer_bin):
    proto = kind.split("_")[1]
    size = int(a.size or (1024 * 1024 if a.profile == "bulk" else 64))
    window = kernelnet.HostWindow()
    window.start()
    attached = {}

    def attach(role, pid):
        attached[role] = collect.Attached(pid)

    run = iperf.run_iperf(proto, size, count=a.count or 0, duration_s=float(a.duration.rstrip("s")) if a.duration else 2.0,
                          rate_bps=a.rate_bps, window=a.window, attach=attach)
    host = window.stop()
    args = {"profile": a.profile, "count": a.count or 0, "duration_s": float(a.duration.rstrip("s")) if a.duration else 2.0,
            "rate_bps": a.rate_bps, "window": a.window}
    peers = []
    for role, name in (("sender", "sender"), ("receiver", "receiver")):
        prefix = os.path.join(work, name)
        summary, _ = iperf.peer_files(run, role, prefix, peer_bin, args)
        with open(prefix + ".csv") as f:
            rows = list(__import__("csv").DictReader(f))
        doc = attached[role].finish(summary, rows, host)
        peers.append({"name": name, "json": prefix + ".json", "csv": prefix + ".csv", "verdicts": prefix + ".verdicts.json", "collectors": doc})
    return peers, run


def find_peer(given):
    for cand in (given, os.environ.get("MDP_PEER"), os.path.join(ROOT, "build", "src", "peer", "mdp_peer")):
        if cand and os.path.exists(cand):
            return cand
    raise SystemExit("baseline: no mdp_peer (give --peer, set MDP_PEER, or build build/src/peer/mdp_peer)")


def find_native(kind, bench_dir):
    for d in (bench_dir, os.environ.get("MDP_BENCH_DIR"), os.path.join(ROOT, "build", "tools", "bench")):
        if d and os.path.exists(os.path.join(d, kind)):
            return os.path.join(d, kind)
    raise SystemExit("baseline: no %s (give --bench-dir, set MDP_BENCH_DIR, or build build/tools/bench/%s)" % (kind, kind))


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("kind", choices=list(NATIVE) + ["iperf_tcp", "iperf_udp"])
    ap.add_argument("--out", required=True)
    ap.add_argument("--count", type=int, default=0)
    ap.add_argument("--size", default="")
    ap.add_argument("--duration", default="")
    ap.add_argument("--pattern", default="uni", choices=["uni", "reqresp"])
    ap.add_argument("--outstanding", type=int, default=0)
    ap.add_argument("--profile", default="iops", choices=["iops", "bulk"])
    ap.add_argument("--rate", type=float, default=0, help="messages per second (native baselines)")
    ap.add_argument("--rate-bps", type=float, default=10e9, help="iperf udp: the rate asked of iperf, bits per second")
    ap.add_argument("--window", type=int, default=0, help="iperf: socket buffer (-w)")
    ap.add_argument("--sender-args", default="")
    ap.add_argument("--receiver-args", default="")
    ap.add_argument("--bench-dir")
    ap.add_argument("--build-dir")
    ap.add_argument("--peer")
    return ap


def main(argv=None):
    a = parser().parse_args(argv)
    peer_bin = find_peer(a.peer)
    os.makedirs(a.out, exist_ok=True)
    work = tempfile.mkdtemp(prefix="baseline_")
    tools = None
    codes = [0]
    try:
        if a.kind in NATIVE:
            results, codes, _ = run_native(a.kind, a, work, find_native(a.kind, a.bench_dir))
            peers = [proc.entry(doc) for proc, _, doc in results]
        else:
            peers, run = run_iperf_pair(a.kind, a, work, peer_bin)
            tools = {"iperf": run["version"]}
    except iperf.Unavailable as e:
        print("unavailable (%s)" % e)
        return 3
    except (RuntimeError, OSError) as e:
        print("baseline: %s" % e, file=sys.stderr)
        return 2
    fp = fingerprint.fingerprint(a.build_dir or os.path.join(ROOT, "build"), tools=tools)
    record, series = run_record.build(peers, fp, peer_bin)
    path = run_record.write(a.out, record, series)
    errors = validate_run.validate(path)
    if errors:
        for e in errors:
            print("baseline: the record does not validate: " + e, file=sys.stderr)
        return 2
    for p in record["peers"]:
        s = p["summary"]
        print("%s %s: %s = %.6g %s (%s); exit %d%s" % (p["name"], s["tool"], s["primary_metric"], s["primary_value"], s["primary_unit"],
                                                      s["primary_label"], s["exit_status"], (": " + s["failure"]) if s["failure"] else ""))
    print("written to %s (run.json, series.csv): %s for goodput claims" % (a.out, "eligible" if record["verdicts"]["eligible"] else "NOT eligible"))
    return 1 if any(codes) or record["verdicts"]["failed"] else 0


if __name__ == "__main__":
    sys.exit(main())
