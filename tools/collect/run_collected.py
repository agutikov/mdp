#!/usr/bin/env python3
"""run_collected.py MDP_PEER [--out DIR] [--alloc-lib LIB] [--count N] [--size S] [--outstanding N] [--pattern P]
                   [--config KEY=VALUE,...] [--sender-args "..."] [--receiver-args "..."]

Runs one sender and one receiver of mdp_peer on loopback with the collectors attached to both, and writes the run record
DIR/run.json and DIR/series.csv (docs/run-record.md: the fingerprint, and for each peer its summary, its collectors'
document and its verdicts, and the verdicts of the run; the statistics time series of both peers) and prints a short
report. The record is checked against docs/run-schema.json (tools/validate_run.py) before the tool says it is written. With --alloc-lib (libmdp_count_allocs.so of a -Dcount_allocs=true build) both peers count their
allocations. Writes nothing outside DIR; reads /proc and runs unprivileged tools only (perf stat only where the host
permits it: otherwise the counters are reported unavailable, with the command the owner may run).
The libraries' timing and recovery histograms are off by default: --config latency_histograms=true,recovery_histograms=true
adds keys to the configuration of both peers; --sender-args and --receiver-args add mdp_peer flags to one side.
"""
import argparse
import csv
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import allocs  # noqa: E402
import collect  # noqa: E402
import fingerprint  # noqa: E402
import kernelnet  # noqa: E402

sys.path.insert(0, os.path.abspath(os.path.join(HERE, "..")))
import run_record  # noqa: E402
import validate_run  # noqa: E402

LOCAL = "127.0.0.1"
COMMON = ["--log-level", "warn", "--stats-interval", "50ms", "--linger", "200ms", "--drain-timeout", "30s"]
CONFIG = "packet_retransmission_timeout=20ms,peer_heartbeat_delay=10ms,retransmission_retry_limit=60"


class Proc:
    def __init__(self, peer, work, name, args, alloc_lib=None, perf=True):
        self.name = name
        self.json = os.path.join(work, name + ".peer.json")
        self.csv = os.path.join(work, name + ".csv")
        self.verdicts = os.path.join(work, name + ".verdicts.json")
        self.counts = os.path.join(work, name + ".allocs") if alloc_lib else None
        cmd = [peer, "--listen", LOCAL + ":0", "--json", self.json, "--csv", self.csv, "--verdicts", self.verdicts, "--config", CONFIG] + COMMON + args
        env = allocs.preload_env(alloc_lib, self.counts) if alloc_lib else None
        self.p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
        self.attached = collect.Attached(self.p.pid, perf=perf, allocs_file=self.counts)
        line = self.p.stdout.readline()
        while line.startswith("[") and "listening on" not in line:
            line = self.p.stdout.readline()
        m = re.search(r"listening on (\S+):(\d+)", line)
        if not m:
            raise SystemExit("%s: no listening line: %r" % (name, line))
        self.port = int(m.group(2))

    def dest(self):
        return "%s:%d" % (LOCAL, self.port)

    def wait(self):
        self.p.communicate(timeout=300)
        return self.p.returncode

    def entry(self, doc):
        """The peer as run_record.build wants it, with the collectors' document."""
        return {"name": self.name, "json": self.json, "csv": self.csv, "verdicts": self.verdicts, "collectors": doc}

    def document(self, host):
        with open(self.json) as f:
            summary = json.load(f)
        with open(self.csv) as f:
            rows = list(csv.DictReader(f))
        return summary, self.attached.finish(summary, rows, host)


def run_pair(peer, work, sender_args, receiver_args=(), alloc_lib=None, perf=True):
    """Run a pair; returns [(Proc, summary, collectors)] and the exit codes."""
    window = kernelnet.HostWindow()
    window.start()
    rx = Proc(peer, work, "receiver", ["--expect-sources", "1"] + list(receiver_args), alloc_lib, perf)
    tx = Proc(peer, work, "sender", ["--dest", rx.dest()] + list(sender_args), alloc_lib, perf)
    codes = [tx.wait(), rx.wait()]
    host = window.stop()
    return [(p,) + p.document(host) for p in (tx, rx)], codes


def report(results, fp):
    out = ["host: " + fp["label"]]
    for proc, summary, doc in results:
        name = proc.name
        p, d, k = doc["process"], doc["derived"], doc["kernel"]
        out.append("== %s (pid %d): %s msgs/s, exit %d" % (name, p.get("pid", 0), summary["msgs_per_s"], summary["exit_status"]))
        if p["available"]:
            out.append("  cpu %.2f s over %.2f s observed (%d samples); rss %s, peak %s; ctx switches %d voluntary, %d involuntary; "
                       "faults %d minor %d major" % (p["cpu_s"], p["observed_s"], p["samples"], p.get("rss_bytes"), p.get("rss_peak_bytes"),
                                                    p["voluntary_ctxt_switches"], p["involuntary_ctxt_switches"], p["minor_faults"],
                                                    p["major_faults"]))
            for t in p["threads"]:
                out.append("    thread %-10s tid %d cpu %.2f s share %.3f" % (t["name"], t["tid"], t["cpu_s"], t.get("cpu_share", 0)))
        else:
            out.append("  process: unavailable (%s)" % p["reason"])
        s = doc["sockets"]
        out.append("  sockets: " + (", ".join("port %d rx-queue peak %d tx-queue peak %d drops %d" % (
            x["local_port"], x["rx_queue_peak"], x["tx_queue_peak"], x["drops"]) for x in s["sockets"])
            if s["available"] else "unavailable (%s)" % s["reason"]))
        ss = s.get("ss", {})
        out.append("  ss -uamn: " + ("Recv-Q peak %d Send-Q peak %d" % (ss["recv_q_peak"], ss["send_q_peak"]) if ss.get("available")
                                      else "unavailable (%s)" % ss.get("reason")))
        pf = doc["perf"]
        if pf["available"]:
            out.append("  perf (%s): " % pf["scope"] + ", ".join("%s %s" % (n, pf[n].get("value", "unavailable (%s)" % pf[n].get("reason")))
                                                               for n in ("cycles", "instructions", "cache_misses")))
        else:
            out.append("  perf: unavailable (%s)%s" % (pf["reason"], "; owner may run: " + pf["owner_command"] if "owner_command" in pf else ""))
        out.append("  derived: " + ", ".join("%s=%s" % (n, ("%.4g" % v) if isinstance(v, float) else v)
                                              for n, v in d.items() if not isinstance(v, dict) and n != "available"))
        a = doc["allocations"]
        out.append("  allocations: " + (("%d allocations, %d bytes, %.2f per message" % (a["allocations"], a["allocated_bytes"],
                                                                                            a["allocations_per_message"]))
                                         if a["available"] else "unavailable (%s)" % a["reason"]))
        st = doc["stability"]
        out.append("  stability: " + ("%d intervals, tx_packets CV %s, stalls %d (longest %.0f ms)" % (
            st["intervals"], ("%.3f" % st["tx_packets_cv"]) if isinstance(st["tx_packets_cv"], float) else "unavailable",
            st["stall_intervals"], st["longest_stall_ms"]) if st["available"] else "unavailable (%s)" % st["reason"]))
    k = results[0][2]["kernel"]
    out.append("host counters over the run (whole network namespace): udp " + (", ".join(
        "%s %d" % (n, v) for n, v in k["udp"].items() if isinstance(v, int) and not isinstance(v, bool)) if k["udp"]["available"] else "unavailable"))
    out.append("  ip fragmentation: " + (", ".join("%s %d" % (n, v) for n, v in k["ip"].items() if isinstance(v, int) and not isinstance(v, bool))
                                         if k["ip"]["available"] else "unavailable"))
    sirq = k["softirq"]
    out.append("  softirq: " + ("NET_RX %d NET_TX %d of %d (NET_RX share %s)" % (
        sirq["net_rx"], sirq["net_tx"], sirq["total"], ("%.3f" % sirq["net_rx_share"]) if isinstance(sirq["net_rx_share"], float)
        else "unavailable") if sirq["available"] else "unavailable (%s)" % sirq["reason"]))
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("peer")
    ap.add_argument("--out", default=tempfile.mkdtemp(prefix="mdp_collected_"))
    ap.add_argument("--alloc-lib")
    ap.add_argument("--build-dir")
    ap.add_argument("--count", default="2000")
    ap.add_argument("--size", default="4KiB")
    ap.add_argument("--outstanding", default="16")
    ap.add_argument("--pattern", default="reqresp")
    ap.add_argument("--config", default="", help="library keys added to both peers (key=value,...)")
    ap.add_argument("--sender-args", default="", help="mdp_peer flags added to the sender (one string)")
    ap.add_argument("--receiver-args", default="", help="mdp_peer flags added to the receiver (one string)")
    a = ap.parse_args()
    global CONFIG
    if a.config:
        CONFIG += "," + a.config
    os.makedirs(a.out, exist_ok=True)
    work = tempfile.mkdtemp(prefix="mdp_collected_work_")
    args = ["--pattern", a.pattern, "--size", a.size, "--count", a.count, "--outstanding", a.outstanding]
    results, codes = run_pair(a.peer, work, args + shlex.split(a.sender_args), shlex.split(a.receiver_args), alloc_lib=a.alloc_lib)
    fp = fingerprint.fingerprint(a.build_dir)
    record, series = run_record.build([proc.entry(doc) for proc, _, doc in results], fp, a.peer)
    path = run_record.write(a.out, record, series)
    errors = validate_run.validate(path)
    if errors:
        for e in errors:
            print("run_collected: the record does not validate: " + e, file=sys.stderr)
        return 2
    print(report(results, fp))
    print("written to %s (run.json, series.csv): %s for goodput claims" % (a.out, "eligible" if record["verdicts"]["eligible"] else "NOT eligible"))
    return 1 if any(codes) else 0


if __name__ == "__main__":
    sys.exit(main())
