#!/usr/bin/env python3
"""run_metrics.py MDP_PEER [--capture DIR] [--alloc-lib LIB]

Runs mdp_peer scenarios on loopback, with the collectors of tools/collect attached to every process, and applies every
invariant check of metric_checks.py to each run. A check that applies to no scenario fails the run: a check that is
never exercised does not hold anything.

  --capture DIR   also write each run as DIR/NAME.json (the fixtures of selftest.py)
  --alloc-lib LIB libmdp_count_allocs.so of a -Dcount_allocs=true build: one more scenario runs with the allocation
                  counter preloaded. Without it the allocation check applies to no scenario and a loud notice says so.
"""
import csv
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "collect"))
import allocs  # noqa: E402
import collect  # noqa: E402
import kernelnet  # noqa: E402
import metric_checks as mc  # noqa: E402
import series as collect_series  # noqa: E402

LOCAL = "127.0.0.1"
COMMON = ["--log-level", "warn", "--stats-interval", "50ms", "--linger", "200ms", "--drain-timeout", "30s"]
FAST = ("packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60,"
        "latency_histograms=true,message_trace_capacity=32,recovery_histograms=true")
BLOCK = 1024


class Proc:
    def __init__(self, peer, work, name, args, alloc_lib=None):
        self.name = name
        self.json = os.path.join(work, name + ".json")
        self.csv = os.path.join(work, name + ".csv")
        self.verdicts = os.path.join(work, name + ".verdicts.json")
        self.counts = os.path.join(work, name + ".allocs") if alloc_lib else None
        cmd = [peer, "--listen", LOCAL + ":0", "--json", self.json, "--csv", self.csv, "--verdicts", self.verdicts] + COMMON + args
        env = allocs.preload_env(alloc_lib, self.counts) if alloc_lib else None
        self.p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
        self.attached = collect.Attached(self.p.pid, allocs_file=self.counts)
        line = self.p.stdout.readline()
        while line.startswith("[") and "listening on" not in line:
            line = self.p.stdout.readline()
        m = re.search(r"listening on (\S+):(\d+)", line)
        if not m:
            raise SystemExit("%s: no listening line: %r" % (name, line))
        self.port = int(m.group(2))
        self.out = ""

    def dest(self):
        return "%s:%d" % (LOCAL, self.port)

    def wait(self, timeout=120):
        out, _ = self.p.communicate(timeout=timeout)
        self.out += out
        return self.p.returncode

    def result(self, host):
        with open(self.json) as f:
            s = json.load(f)
        with open(self.csv) as f:
            rows = list(csv.DictReader(f))
        with open(self.verdicts) as f:
            verdicts = json.load(f)
        return {"name": self.name, "s": s, "series": rows, "collected": self.attached.finish(s, rows, host), "verdicts": verdicts}


def scenario(peer, name, sender_args, receiver_args=(), senders=1, config=FAST, faults=False, fixed_size=None,
             limits=None, equal_sources=False, alloc_lib=None):
    work = tempfile.mkdtemp(prefix="mdp_metrics_%s_" % name)
    cfg = ["--config", config]
    window = kernelnet.HostWindow()
    window.start()
    rx = Proc(peer, work, "receiver", cfg + list(receiver_args) + (["--expect-sources", str(senders)] if senders else []),
              alloc_lib)
    txs = []
    for i in range(senders):
        txs.append(Proc(peer, work, "sender%d" % i if senders > 1 else "sender", cfg + ["--dest", rx.dest()] + list(sender_args),
                        alloc_lib))
    codes = [t.wait() for t in txs] + [rx.wait()]
    procs = txs + [rx]
    host = window.stop()
    run = {"name": name, "peers": [p.result(host) for p in procs], "fixed_size": fixed_size, "faults": faults,
           "closed": True, "block": BLOCK, "limits": limits or {}, "equal_sources": equal_sources, "exit_codes": codes}
    return run


def scenarios(peer, alloc_lib=None):
    yield scenario(peer, "uni_4k", ["--size", "4KiB", "--count", "600", "--outstanding", "16"], fixed_size=4096)
    yield scenario(peer, "reqresp_4k", ["--pattern", "reqresp", "--size", "4KiB", "--count", "600", "--outstanding", "16"],
                   fixed_size=4096)
    yield scenario(peer, "open_loop", ["--size", "512", "--rate", "1000msg/s", "--duration", "0.4s"], fixed_size=512)
    yield scenario(peer, "open_loop_reqresp", ["--pattern", "reqresp", "--size", "512", "--rate", "1000msg/s", "--duration", "0.4s"],
                   fixed_size=512)
    yield scenario(peer, "drop_4k", ["--size", "4KiB", "--count", "400", "--outstanding", "16", "--drop-rate", "0.05",
                                      "--seed", "7"], faults=True, fixed_size=4096)
    yield scenario(peer, "large_drop", ["--size", "256KiB", "--count", "6", "--outstanding", "2", "--drop-rate", "0.03",
                                         "--dup-rate", "0.02", "--seed", "5"],
                   config=FAST + ",max_reassembly_bytes=16M", faults=True, fixed_size=256 * 1024,
                   limits={"max_reassembly_bytes": 16 * 1024 * 1024})
    # scripted faults: 4 datagrams lost in a burst and every 7th copied
    yield scenario(peer, "script_burst", ["--size", "4KiB", "--count", "300", "--outstanding", "16", "--script", "drop@60x4",
                                           "--script", "dup@7/7"], faults=True, fixed_size=4096)
    # an outage of 250 ms with a 20 ms timeout: resends 20, 60, 140, 300 and 620 ms after the first send; the first not before 250 ms is the 4th
    yield scenario(peer, "script_outage_reqresp", ["--pattern", "reqresp", "--size", "4KiB", "--count", "200", "--outstanding", "8",
                                                    "--outage", "250ms"], faults=True, fixed_size=4096)
    yield scenario(peer, "script_reorder", ["--size", "1KiB", "--count", "300", "--outstanding", "16", "--script", "delay@2/5+3ms"],
                   faults=True, fixed_size=1024)
    yield scenario(peer, "three_to_one", ["--size", "1KiB", "--count", "150", "--outstanding", "8"], senders=3,
                   fixed_size=1024, equal_sources=True)
    if alloc_lib:  # the allocation counter is preloaded into both peers
        yield scenario(peer, "alloc_4k", ["--size", "4KiB", "--count", "600", "--outstanding", "16"], fixed_size=4096,
                       alloc_lib=alloc_lib)


SERIES_FIXTURES = ("uni_4k", "large_drop")  # the fixtures that keep their time series


def keep_of(n):
    """Indices of at most 6 samples of n, always the first and the last."""
    return {round(i * (n - 1) / 5) for i in range(6)} if n > 6 else set(range(n))


def thin(run):
    """A fixture: the same run with at most 6 samples per time series (always the first and the last), and
    no series at all except in SERIES_FIXTURES; the collectors' own series are thinned the same way and their
    stability figures taken again from the thinned series."""
    out = json.loads(json.dumps(run))
    for p in out["peers"]:
        ev = p["verdicts"]["evidence"]
        keep = keep_of(len(ev["series"]))
        ev["series"] = [x for i, x in enumerate(ev["series"]) if i in keep]
        proc = p["collected"]["process"]
        if proc["available"]:
            keep = keep_of(len(proc["series"]))
            proc["series"] = [r for i, r in enumerate(proc["series"]) if i in keep]
        if run["name"] not in SERIES_FIXTURES:
            p["series"] = None
            p["collected"]["stability"] = collect_series.stability([])
            continue
        times = sorted({float(r["t_ms"]) for r in p["series"]})
        keep = {times[round(i * (len(times) - 1) / 5)] for i in range(6)} if len(times) > 6 else set(times)
        p["series"] = [r for r in p["series"] if float(r["t_ms"]) in keep]
        p["collected"]["stability"] = collect_series.stability(p["series"])
    return out


def main():
    argv = sys.argv[1:]
    capture = None
    if "--capture" in argv:
        i = argv.index("--capture")
        capture = argv[i + 1]
        del argv[i:i + 2]
    alloc_lib = None
    if "--alloc-lib" in argv:
        i = argv.index("--alloc-lib")
        alloc_lib = argv[i + 1]
        del argv[i:i + 2]
    peer = argv[0]
    applied = {k: 0 for k, (_, kind) in mc.CHECKS.items() if kind == "run"}
    failures = []
    for run in scenarios(peer, alloc_lib):
        name = run["name"]
        for p in run["peers"]:
            if p["s"]["exit_status"] != 0:
                failures.append("%s/%s: exit status %d: %s" % (name, p["name"], p["s"]["exit_status"], p["s"]["failure"]))
        line = []
        for cid, (fn, kind) in mc.CHECKS.items():
            if kind != "run":
                continue
            try:
                bad = fn(run)
            except mc.NotApplicable:
                line.append("%s=na" % cid)
                continue
            applied[cid] += 1
            if bad:
                line.append("%s=FAIL" % cid)
                failures += ["%s: %s: %s" % (name, cid, b) for b in bad]
            else:
                line.append("%s=ok" % cid)
        print("%s: %s" % (name, " ".join(line)))
        if capture:
            os.makedirs(capture, exist_ok=True)
            with open(os.path.join(capture, name + ".json"), "w") as f:
                json.dump(thin(run), f, separators=(",", ":"), sort_keys=True)
    for cid, n in applied.items():
        if n == 0 and cid in mc.NEEDS_ALLOCATION_BUILD and not alloc_lib:
            sys.stderr.write("\n" + "!" * 72 + "\nNOTICE: check %s NOT exercised: no allocation counter (-Dcount_allocs=true "
                             "build) was given.\n" % cid + "!" * 72 + "\n")
        elif n == 0:
            failures.append("check %s applied to no scenario" % cid)
    for f in failures:
        print("FAILED: " + f)
    print("run_metrics: %d checks applied, %d failures" % (sum(applied.values()), len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
