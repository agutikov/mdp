#!/usr/bin/env python3
"""Cost of the library's timing: the same loopback scenario with the timing off, with the latency
histograms, with the message trace, and with both, interleaved over several repeats.

Scenario (as tools/compare_original/run.py): two mdp_peer processes, one sender and one receiver, 1 KiB
messages (one datagram each), closed loop with --outstanding messages in flight, a fixed number of
messages, every library and application thread pinned to its own physical core. Per run it takes
  - messages per second at the receiver (goodput: verified, drained) and the sender's confirmed rate,
  - process CPU seconds (user + system, getrusage) of both processes, per message,
  - with `perf stat` when it is permitted (-e cycles:u,instructions:u, P-core and E-core parts summed; user space only
    when /proc/sys/kernel/perf_event_paranoid is 2): user cycles and instructions per message.
If perf cannot count, the run says so and the CPU seconds stand in.

Usage: tools/overhead_timing.py [--repeats 5] [--count 300000] [--peer PATH] [--out FILE]
The peer defaults to the benchmark build (tools/bench_build.sh). It prints the conditions first
(power source, platform profile, governor): a number is a result only on AC and the performance profile.
"""
import argparse
import json
import os
import re
import shutil
import socket
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

MODES = [
    ("off", ""),
    ("histograms", "latency_histograms=true"),
    ("trace", "message_trace_capacity=65536"),
    ("histograms+trace", "latency_histograms=true,message_trace_capacity=65536"),
]
EVENTS = "cycles:u,instructions:u"  # on a hybrid CPU perf reports the P-core and the E-core part: summed


def read(path, default="?"):
    try:
        return open(path).read().strip()
    except OSError:
        return default


def conditions():
    cpu0 = "/sys/devices/system/cpu/cpu0/cpufreq/"
    return [
        "date: " + time.strftime("%Y-%m-%d %H:%M:%S"),
        "kernel: " + os.uname().release,
        "ac online: " + read("/sys/class/power_supply/ACAD/online"),
        "platform profile: " + read("/sys/firmware/acpi/platform_profile"),
        "governor: " + read(cpu0 + "scaling_governor") + "  epp: " + read(cpu0 + "energy_performance_preference"),
        "load average: " + read("/proc/loadavg"),
        "perf_event_paranoid: " + read("/proc/sys/kernel/perf_event_paranoid"),
    ]


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def perf_works():
    if not shutil.which("perf"):
        return False
    r = subprocess.run(["perf", "stat", "-x,", "-e", EVENTS, "taskset", "-c", "0", "true"], capture_output=True, text=True)
    return r.returncode == 0 and "not supported" not in r.stderr and re.search(r"^\d+,,.*cycles", r.stderr, re.M) is not None


def perf_counts(path):
    out = {}
    for line in open(path):
        f = line.strip().split(",")
        if len(f) > 2 and f[0].isdigit():
            k = "cycles" if "cycles" in f[2] else "instructions"
            out[k] = out.get(k, 0) + int(f[0])
    return out


def run_once(peer, extra, count, outstanding, use_perf):
    work = tempfile.mkdtemp(prefix="overhead_")
    port = free_port()
    cfg = "peer_heartbeat_delay=10ms" + ("," + extra if extra else "")
    common = ["--log-level", "warn", "--quiet", "--linger", "200ms", "--config", cfg]

    def cmd(name, args):
        c = [peer] + common + ["--json", os.path.join(work, name + ".json")] + args
        if use_perf:
            c = ["perf", "stat", "-x,", "-e", EVENTS, "-o", os.path.join(work, name + ".perf")] + c
        return c

    rx = subprocess.Popen(cmd("rx", ["--listen", "127.0.0.1:%d" % port, "--cpu-receiver", "0", "--cpu-sender", "2",
                                      "--cpu-app", "4", "--expect-sources", "1"]),
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.5)
    tx = subprocess.Popen(cmd("tx", ["--dest", "127.0.0.1:%d" % port, "--cpu-receiver", "6", "--cpu-sender", "8",
                                      "--cpu-app", "10", "--size", "1KiB", "--count", str(count),
                                      "--outstanding", str(outstanding)]),
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    tx.wait(timeout=600)
    rx.wait(timeout=600)
    r = {}
    for n in ("rx", "tx"):
        s = json.load(open(os.path.join(work, n + ".json")))
        r[n] = s
        if use_perf:
            r[n + "_perf"] = perf_counts(os.path.join(work, n + ".perf"))
    shutil.rmtree(work, ignore_errors=True)
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repeats", type=int, default=5)
    ap.add_argument("--count", type=int, default=300000)
    ap.add_argument("--outstanding", type=int, default=256)
    ap.add_argument("--peer")
    ap.add_argument("--out")
    a = ap.parse_args()
    peer = a.peer or subprocess.run([os.path.join(ROOT, "tools", "bench_build.sh")], capture_output=True, text=True,
                                    check=True).stdout.strip().splitlines()[-1]
    use_perf = perf_works()
    lines = conditions() + ["peer: " + os.path.relpath(peer, ROOT), "perf counters: " + ("yes (user space)" if use_perf else "NOT permitted: CPU seconds only"),
                            "scenario: 1 KiB, %d messages, closed loop, %d outstanding, %d repeats, modes interleaved" % (a.count, a.outstanding, a.repeats)]
    results = {m: [] for m, _ in MODES}
    for i in range(a.repeats):
        for m, extra in MODES:
            r = run_once(peer, extra, a.count, a.outstanding, use_perf)
            row = {"rate": r["rx"]["msgs_per_s"], "cpu_s": r["rx"]["cpu_user_s"] + r["rx"]["cpu_system_s"] + r["tx"]["cpu_user_s"] + r["tx"]["cpu_system_s"],
                   "clean": r["rx"]["exit_status"] == 0 and r["tx"]["exit_status"] == 0}
            if use_perf:
                row["cycles"] = r["rx_perf"].get("cycles", 0) + r["tx_perf"].get("cycles", 0)
                row["instructions"] = r["rx_perf"].get("instructions", 0) + r["tx_perf"].get("instructions", 0)
            results[m].append(row)
            print("repeat %d %-17s rate %.0f msg/s  cpu %.2f s%s%s" % (i + 1, m, row["rate"], row["cpu_s"],
                  ("  cycles/msg %.0f  instr/msg %.0f" % (row["cycles"] / a.count, row["instructions"] / a.count)) if use_perf else "",
                  "" if row["clean"] else "  NOT CLEAN"), file=sys.stderr)
    lines.append("")
    base = None
    hdr = "mode               msg/s (median)  spread     cpu us/msg   " + ("cycles/msg  instr/msg  " if use_perf else "") + "vs off (cpu)"
    lines.append(hdr)
    for m, _ in MODES:
        rows = results[m]
        med = lambda k: statistics.median(r[k] for r in rows)
        rates = [r["rate"] for r in rows]
        cpu_us = med("cpu_s") * 1e6 / a.count
        if base is None:
            base = cpu_us
        line = "%-18s %10.0f  %5.1f%%   %10.2f   " % (m, med("rate"), 100 * (max(rates) - min(rates)) / med("rate"), cpu_us)
        if use_perf:
            line += "%9.0f  %9.0f  " % (med("cycles") / a.count, med("instructions") / a.count)
        line += "%+.1f%%" % (100 * (cpu_us / base - 1))
        if not all(r["clean"] for r in rows):
            line += "  (a run was not clean)"
        lines.append(line)
    text = "\n".join(lines) + "\n"
    print(text)
    if a.out:
        open(a.out, "w").write(text)


if __name__ == "__main__":
    main()
