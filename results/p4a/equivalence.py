#!/usr/bin/env python3
"""equivalence.py REF_BUILD NEW_BUILD: are two builds the same program? (default configuration; no timing is judged)

REF_BUILD and NEW_BUILD are meson build directories (results/p4a/build_pair.sh makes them). Two parts:

  wire     the scenario of tools/invariance/run.py (a sender of N messages of 1 KiB to a receiver, every datagram logged by the
           tap), with the test peer of each build, alone, beside an idle second instance, and without retransmission. Held: every
           condition of the harness in every run, equal exact summaries, and one set of (id, flags, size, payload hash) of the data
           received, the same in every run of both builds.
  peer     scenarios of mdp_peer pairs, every scenario with the four pairings senders x receivers of {ref, new} (so that each
           build also talks to the other). Held against the pairing ref/ref, per peer: exit status, the status of every verdict,
           the counts of messages and bytes sent, confirmed and verified, and the digest of the delivered set (in total and per
           source). Every run is also put through tools/verify_run.py (a pair's documents together). Counts of datagrams and
           retransmissions depend on timing and are not compared; the table shows them, so that a scenario with faults shows
           the faults acted. `mdp_peer` ends with the stop sequence, so closing notices are
           sent; no scenario makes a peer refuse a message while closing, which the table shows (`refused`).

Exit status 0 when everything held, 1 otherwise. Output on standard output.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "invariance"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tests"))
import run as inv  # noqa: E402  (tools/invariance/run.py)
import verify_run  # noqa: E402

LOCAL = "127.0.0.1"
COMMON = ["--log-level", "warn", "--stats-interval", "20ms", "--linger", "300ms", "--drain-timeout", "30s"]
FAST = "packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60"
PAIRINGS = (("ref", "ref"), ("new", "new"), ("ref", "new"), ("new", "ref"))  # (senders, receivers)
FIELDS = ("role", "tx_messages", "tx_payload_bytes", "tx_confirmed", "tx_timed_out", "tx_refused", "requests_sent",
          "responses_received", "responses_sent", "requests_timed_out", "rx_verified", "rx_verified_bytes", "rx_mismatches",
          "rx_duplicates", "rx_missing", "rx_sources", "rx_sources_ended", "delivered_digest", "verification_clean",
          "primary_label", "drain_completed")


# ------------------------------------------------------------------------------------------------------------------- wire
def wire(builds, count, repeat):
    print("## wire: tools/invariance/run.py's scenario, %d messages of 1 KiB, %d run(s) of each build and mode\n" % (count, repeat))
    print("| mode | build | run | sent | received | lost | highest id | flags X / Y | sha256 of the received set | holds |")
    print("| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |")
    bad = []
    exacts, sets = {}, {}
    with tempfile.TemporaryDirectory(prefix="equivalence-") as wd:
        tap = inv.build_tap(wd)
        for rep in range(repeat):
            for mode, label in (("helper", "alone"), ("helper2", "idle second instance"), ("noretx", "no retransmission")):
                for name in (("ref", "new") if rep % 2 == 0 else ("new", "ref")):
                    r = inv.run_once(os.path.join(builds[name], "tests", "helper_peer"), tap, count, wd, mode)
                    rows = inv.read_tap(os.path.join(wd, "y.tap"))
                    got = sorted({(x[2], x[1], x[3], x[5]) for x in rows if x[0] == "R" and not x[1] & 0x80})
                    digest = hashlib.sha256(repr(got).encode()).hexdigest()[:16]
                    exact = r["exact"]
                    exacts.setdefault(mode, set()).add(exact)
                    sets.setdefault("all", set()).add(digest)
                    if r["problems"]:
                        bad.append("wire %s %s: %s" % (label, name, "; ".join(r["problems"])))
                    print("| %s | %s | %d | %d | %d | %d | %d | %s / %s | %s | %s |" % (
                        label, name, rep + 1, r["sent"], len(got), r["lost"], r["maxrecv"], ",".join(exact[1]), ",".join(exact[2]), digest,
                        "yes" if not r["problems"] else "no"))
                    sys.stdout.flush()
    for mode, e in exacts.items():
        if len(e) != 1:
            bad.append("wire %s: exact summaries differ: %s" % (mode, e))
    if len(sets["all"]) != 1:
        bad.append("wire: the received sets differ: %s" % sets["all"])
    print()
    return bad


# ------------------------------------------------------------------------------------------------------------------- peer
class Peer:
    def __init__(self, work, binary, name, args, listen):
        self.name, self.binary = name, binary
        base = os.path.join(work, name)
        self.json, self.verdicts = base + ".json", base + ".verdicts.json"
        self.argv = [binary, "--listen", listen, "--json", self.json, "--verdicts", self.verdicts] + COMMON + args
        self.p = subprocess.Popen(self.argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.out = ""
        line = self.p.stdout.readline()
        while line and "listening on" not in line:
            self.out += line
            line = self.p.stdout.readline()
        m = re.search(r"listening on (\S+):(\d+)", line)
        if not m:
            self.p.kill()
            raise RuntimeError("%s did not start: %s" % (name, self.out + line))
        self.port = int(m.group(2))

    def wait(self):
        try:
            out, _ = self.p.communicate(timeout=180)
        except subprocess.TimeoutExpired:
            self.p.kill()
            out, _ = self.p.communicate()
        self.out += out or ""
        self.rc = self.p.returncode
        with open(self.json) as f:
            self.summary = json.load(f)
        with open(self.verdicts) as f:
            self.doc = json.load(f)
        return self


def receiver(args, config=()):
    return ["--expect-sources", str(args), "--duration", "120s"] + list(config)


def one_to_one(load, both=()):
    def run(start):
        r = start("recv", "r", receiver(1, both), "%s:0" % LOCAL)
        s = start("send", "s", ["--dest", "%s:%d" % (LOCAL, r.port), "--id", "7"] + list(both) + load, "%s:0" % LOCAL)
        return [s, r]
    return run


def reqresp(load, both=()):
    def run(start):
        r = start("recv", "r", receiver(1, list(both) + ["--pattern", "reqresp", "--id", "9"]), "%s:0" % LOCAL)
        s = start("send", "s", ["--pattern", "reqresp", "--dest", "%s:%d" % (LOCAL, r.port), "--id", "7"] + list(both) + load, "%s:0" % LOCAL)
        return [s, r]
    return run


def bi(load):
    def run(start):
        pa, pb = inv.free_port(), inv.free_port()
        a = start("send", "a", ["--pattern", "bi", "--dest", "%s:%d" % (LOCAL, pb), "--expect-sources", "1", "--id", "7"] + load, "%s:%d" % (LOCAL, pa))
        b = start("recv", "b", ["--pattern", "bi", "--dest", "%s:%d" % (LOCAL, pa), "--expect-sources", "1", "--id", "9"] + load, "%s:%d" % (LOCAL, pb))
        return [a, b]
    return run


def many_to_one(n, load):
    def run(start):
        r = start("recv", "r", receiver(n), "%s:0" % LOCAL)
        ss = [start("send", "s%d" % i, ["--dest", "%s:%d" % (LOCAL, r.port), "--id", str(11 + i), "--seed", str(i + 1)] + load, "%s:0" % LOCAL) for i in range(n)]
        return ss + [r]
    return run


def one_to_many(weights, load):
    def run(start):
        rs = [start("recv", "r%d" % i, receiver(1), "%s:0" % LOCAL) for i in range(len(weights))]
        dests = []
        for r, w in zip(rs, weights):
            dests += ["--dest", "%s:%d@%d" % (LOCAL, r.port, w)]
        s = start("send", "s", dests + ["--id", "7"] + load, "%s:0" % LOCAL)
        return [s] + rs
    return run


def two_to_two(load):
    def run(start):
        rs = [start("recv", "r%d" % i, receiver(2), "%s:0" % LOCAL) for i in range(2)]
        ss = [start("send", "s%d" % i, ["--dest", "%s:%d" % (LOCAL, rs[0].port), "--dest", "%s:%d" % (LOCAL, rs[1].port), "--id", str(21 + i)] + load, "%s:0" % LOCAL)
              for i in range(2)]
        return ss + rs
    return run


def faults(extra, config=FAST):
    both = ["--config", config, "--linger", "800ms"] + extra
    return one_to_one(["--count", "1000", "--size", "64-3000"], both)


SCENARIOS = (
    ("uni 1:1, sizes 64 B to 4 KiB", one_to_one(["--count", "20000", "--size", "64,1KiB,1400,4KiB", "--seed", "5"])),
    ("uni 1:1, 64 B", one_to_one(["--count", "50000", "--size", "64", "--seed", "1"])),
    ("uni 1:1, 64 KiB to 1 MiB", one_to_one(["--count", "200", "--size", "64KiB-1MiB", "--seed", "2"])),
    ("uni 1:1, 8 KiB blocks, 1 KiB to 1 MiB", one_to_one(["--count", "300", "--size", "1KiB-1MiB", "--seed", "4"], ["--block-size", "8KiB"])),
    ("reqresp 1:1, 4 KiB, 4 KiB blocks, 64 open", reqresp(["--count", "20000", "--size", "4KiB", "--outstanding", "64"], ["--block-size", "4KiB"])),
    ("reqresp 1:1, 4 KiB, 1 KiB blocks, 64 open", reqresp(["--count", "20000", "--size", "4KiB", "--outstanding", "64"])),
    ("bi 1:1, 64 B to 3000 B", bi(["--count", "5000", "--size", "64-3000", "--seed", "3"])),
    ("4:1", many_to_one(4, ["--count", "3000", "--size", "64-3000"])),
    ("1:4, weights 1 1 2 4", one_to_many([1, 1, 2, 4], ["--count", "8000", "--size", "64-3000", "--seed", "6"])),
    ("2:2", two_to_two(["--count", "4000", "--size", "64-3000", "--seed", "8"])),
    ("faults: drop 10 %, seed 3", faults(["--drop-rate", "0.1", "--seed", "3"])),
    ("faults: duplicate 20 %, seed 3", faults(["--dup-rate", "0.2", "--seed", "3"])),
    ("faults: reorder 20 %, seed 3", faults(["--reorder-rate", "0.2", "--seed", "3"])),
    ("faults: drop 5 %, duplicate and reorder 10 %, seed 3", faults(["--drop-rate", "0.05", "--dup-rate", "0.1", "--reorder-rate", "0.1", "--seed", "3"])),
    ("faults: corrupt 10 % with crc32c, seed 3", faults(["--corrupt-rate", "0.1", "--corrupt-min-size", "1044", "--seed", "3"], "checksum=crc32c," + FAST)),
)


def observed(peers):
    """{peer name: what is compared} of one run."""
    out = {}
    for p in peers:
        o = {k: p.summary[k] for k in FIELDS}
        o["exit"] = p.rc
        o["verdicts"] = {n: v["status"] for n, v in p.doc["verdicts"].items()}
        o["eligible"] = p.doc["eligible"]
        o["sources"] = sorted((s["src"], s["stream"], s["received"], s["announced"], s["ended"], s["digest"]) for s in p.summary["sources"])
        out[p.name] = o
    return out


def peer_scenarios(builds):
    print("## peer: mdp_peer pairs, default configuration; pairing = build of the senders > build of the receivers\n")
    print("| scenario | pairing | exit statuses | sent | confirmed | verified | refused | delivered digests (receivers) | verdicts failed | pair eligible | equal to ref>ref | filters dropped / duplicated / delayed / corrupted | datagrams and blocks sent again |")
    print("|" + " --- |" * 13)
    bad = []
    binaries = {n: os.path.join(d, "src", "peer", "mdp_peer") for n, d in builds.items()}
    for title, scenario in SCENARIOS:
        base = None
        for senders, receivers in PAIRINGS:
            with tempfile.TemporaryDirectory(prefix="equivalence-peer-") as work:
                started = []

                def start(side, name, args, listen):
                    p = Peer(work, binaries[senders if side == "send" else receivers], name, args, listen)
                    started.append(p)
                    return p
                try:
                    peers = scenario(start)
                    for p in peers:
                        p.wait()
                finally:
                    for p in started:
                        if p.p.poll() is None:
                            p.p.kill()
                got = observed(peers)
                counters = [p.summary["stats"]["counters"] for p in peers]

                def total(*names):
                    return sum(c[n] for c in counters for n in names)
                acted = " / ".join(str(total(*n)) for n in (("filter_tx_dropped", "filter_rx_dropped"), ("filter_duplicated",), ("filter_delayed",), ("filter_corrupted",)))
                again = total("retransmissions_data", "blocks_retransmitted")
                report, ok = verify_run.check_run([p.verdicts for p in peers], binaries["new"], [p.json for p in peers])
                eligible = bool(ok and report["eligible"])
            label = "%s>%s" % (senders, receivers)
            if base is None:
                base = got
            diff = []
            for name in sorted(base):
                for k in sorted(base[name]):
                    if got[name][k] != base[name][k]:
                        diff.append("%s.%s: %r, ref>ref %r" % (name, k, got[name][k], base[name][k]))
            failed = sorted({"%s.%s" % (n, v) for n, o in got.items() for v, s in o["verdicts"].items() if s == "fail"})
            if diff:
                bad.append("%s %s: %s" % (title, label, "; ".join(diff)))
            if failed or not eligible or any(o["exit"] != 0 for o in got.values()):
                bad.append("%s %s: not a clean run: exit %s, failed %s, eligible %s %s" % (
                    title, label, {n: o["exit"] for n, o in got.items()}, failed, eligible, report["errors"]))
            names = sorted(got)
            print("| %s | %s | %s | %d | %d | %d | %d | %s | %s | %s | %s | %s | %d |" % (
                title, label, " ".join(str(got[n]["exit"]) for n in names),
                sum(o["tx_messages"] for o in got.values()), sum(o["tx_confirmed"] for o in got.values()),
                sum(o["rx_verified"] for o in got.values()), sum(o["tx_refused"] for o in got.values()),
                " ".join(got[n]["delivered_digest"] for n in names if got[n]["rx_verified"] > 0),
                ", ".join(failed) or "none", "yes" if eligible else "no", "yes" if not diff else "NO", acted, again))
            sys.stdout.flush()
    print()
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("ref_build")
    ap.add_argument("new_build")
    ap.add_argument("--count", type=int, default=2000, help="messages of the wire scenario")
    ap.add_argument("--repeat", type=int, default=2, help="runs of each build and mode of the wire scenario")
    a = ap.parse_args()
    builds = {"ref": os.path.abspath(a.ref_build), "new": os.path.abspath(a.new_build)}
    print("# Equivalence of two builds\n")
    for n in ("ref", "new"):
        tree = os.path.abspath(os.path.join(builds[n], "..", ".."))
        head = subprocess.run(["git", "-C", tree, "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
        print("* %s: commit %s" % (n, head))
    print()
    bad = wire(builds, a.count, a.repeat)
    bad += peer_scenarios(builds)
    print("## verdict\n")
    if bad:
        print("\n".join("* DIFFERS: " + b for b in bad))
        return 1
    print("equivalent: %d wire runs and %d peer runs (%d scenarios x %d pairings) held every condition and equal the reference" % (
        a.repeat * 6, len(SCENARIOS) * len(PAIRINGS), len(SCENARIOS), len(PAIRINGS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
