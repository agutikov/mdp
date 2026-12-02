#!/usr/bin/env python3
"""Controlled throughput comparison: the original (tag mdp-original) against
this tree, 1:1 on loopback, 1 KiB messages, at maximum rate.

Both builds have the same Meson build type (BUILDTYPE / --buildtype, default
release; tools/bench_build.sh and tools/build_original.sh). Threads are pinned:

  original  receiver process  taskset --rcpu (its receiver and sender thread)
            sender process    taskset --scpu
  current   receiver process  library receiver/sender thread on the two CPUs of
                              --rcpu, application threads on --rapp
            sender process    likewise with --scpu and --sapp

The original generates its load inside its sender thread; this tree's mdp_peer
generates, verifies and handles events in application threads, which get
their own CPU so that the library threads have the same two CPUs as the
original's threads.

What is compared (they are not the same quantity, Q-003):
  original  packets/s on the wire, per second as the peer prints them (the first
            two lines dropped: a zero line at start and, for the receiver, an
            interval the sender ran only partly): sender tx (all datagrams),
            receiver rx (all), receiver data datagrams. Nothing is
            retransmitted or verified.
  current   sender: messages/s confirmed as received (closed loop, --outstanding),
            library datagrams sent/s; receiver: verified, drained messages/s
            (goodput), library datagrams received/s; over the window after
            --warmup.
  both      UDP datagrams the kernel dropped at a full socket receive buffer
            during the run (RcvbufErrors of /proc/net/snmp: host-wide, so
            nothing else may use UDP heavily meanwhile);
            busy share of every pinned CPU over the measured window and the
            CPU microseconds it spent per message received (busy / receiver
            rate; for the original per data datagram), from /proc/stat (user + system + irq + softirq: on loopback the kernel's
            receive path runs in the sender's softirq and is not in the
            threads' own CPU times).

Usage: tools/compare_original/run.py [--repeats 3] [--seconds 8] [--which both]
       [--current-args "..."] [--current-rargs "..."] [--label name] [--out file]
"""

import argparse
import json
import glob
import os
import re
import shlex
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def sh(cmd, **kw):
    return subprocess.run(cmd, shell=True, capture_output=True, text=True, **kw).stdout.strip()


def read(path, default="?"):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return default


def conditions(buildtype, orig, cur):
    cpu0 = "/sys/devices/system/cpu/cpu0/cpufreq"
    lines = [
        "date: " + time.strftime("%Y-%m-%d %H:%M:%S"),
        "kernel: " + os.uname().release,
        "cpu: " + sh("grep -m1 'model name' /proc/cpuinfo | cut -d: -f2").strip(),
        "governor: %s  driver: %s  epp: %s  no_turbo: %s" % (
            read(cpu0 + "/scaling_governor"), read(cpu0 + "/scaling_driver"),
            read(cpu0 + "/energy_performance_preference"),
            read("/sys/devices/system/cpu/intel_pstate/no_turbo")),
        "power: ac online %s  platform profile %s" % (
            " ".join(read(p) for p in sorted(glob.glob("/sys/class/power_supply/*/online"))) or "?",
            read("/sys/firmware/acpi/platform_profile")),
        "loopback qdisc: " + (sh("tc qdisc show dev lo | head -1") or "?"),
        "net.core rmem_max/wmem_max: %s / %s" % (read("/proc/sys/net/core/rmem_max"), read("/proc/sys/net/core/wmem_max")),
        "load average: " + read("/proc/loadavg"),
        "build type: %s (original: %s; current: %s)" % (
            buildtype,
            sh("meson introspect --buildoptions %s | python3 -c \"import json,sys;print([o['value'] for o in json.load(sys.stdin) if o['name'] in ('buildtype','optimization')])\"" % shlex.quote(os.path.dirname(os.path.dirname(os.path.dirname(orig))))),
            sh("meson introspect --buildoptions %s | python3 -c \"import json,sys;print([o['value'] for o in json.load(sys.stdin) if o['name'] in ('buildtype','optimization')])\"" % shlex.quote(os.path.dirname(os.path.dirname(os.path.dirname(cur)))))),
        "original peer: " + os.path.relpath(orig, ROOT),
        "current peer: " + os.path.relpath(cur, ROOT),
    ]
    return lines


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def cpu_times():
    t = {}
    with open("/proc/stat") as f:
        for line in f:
            m = re.match(r"cpu(\d+) (.*)", line)
            if m:
                v = [int(x) for x in m.group(2).split()]
                busy = v[0] + v[1] + v[2] + v[5] + v[6] + v[7]
                t[int(m.group(1))] = (busy, busy + v[3] + v[4])
    return t


def udp_counters():
    """The kernel's UDP counters (/proc/net/snmp): drops at the socket are RcvbufErrors."""
    with open("/proc/net/snmp") as f:
        rows = [line.split() for line in f if line.startswith("Udp:")]
    return dict(zip(rows[0][1:], map(int, rows[1][1:])))


def udp_delta(a, b):
    return {k: b[k] - a[k] for k in ("InDatagrams", "RcvbufErrors", "SndbufErrors", "InErrors") if k in a}


def busy_share(a, b, cpus):
    r = {}
    for c in cpus:
        db = b[c][0] - a[c][0]
        dt = b[c][1] - a[c][1]
        r[c] = 100.0 * db / dt if dt else float("nan")
    return r


def rss_mib(pid):
    try:
        for line in open("/proc/%d/status" % pid):
            if line.startswith("VmRSS:"):
                return int(line.split()[1]) / 1024.0
    except OSError:
        pass
    return float("nan")


def cpus_of(spec):
    out = []
    for part in spec.split(","):
        if "-" in part:
            lo, hi = part.split("-")
            out += list(range(int(lo), int(hi) + 1))
        elif part:
            out.append(int(part))
    return out


def run_original(peer, secs, rcpu, scpu, tmp):
    yp, xp = free_port(), free_port()
    yout, xout = open(os.path.join(tmp, "oy.out"), "w"), open(os.path.join(tmp, "ox.out"), "w")
    u0 = udp_counters()
    y = subprocess.Popen(["taskset", "-c", rcpu, "stdbuf", "-oL", peer, "127.0.0.1", str(yp)], stdout=yout, stderr=subprocess.STDOUT)
    time.sleep(0.5)
    x = subprocess.Popen(["taskset", "-c", scpu, "stdbuf", "-oL", peer, "127.0.0.1", str(xp), "127.0.0.1", str(yp)],
                         stdout=xout, stderr=subprocess.STDOUT)
    t0 = time.time()
    time.sleep(1.0)
    a = cpu_times()
    time.sleep(max(0.5, secs - 2.0))
    b = cpu_times()
    time.sleep(max(0.0, t0 + secs - time.time()))
    for p in (x, y):
        p.kill()
    for p in (x, y):
        p.wait()
    u1 = udp_counters()
    yout.close()
    xout.close()

    def series(path, key):
        v = []
        for line in open(path):
            if line.startswith("send:"):
                m = re.search(key + r": ([\d.]+)M pps\s+([\d.]+)MiB/s", line)
                if m:
                    v.append(float(m.group(1)) * 1e6)
        # Each peer prints a zero line at its start; the receiver's next interval is partial (the
        # sender starts 0.5 s later): the first two lines are dropped, every later one is a full interval.
        v = v[2:] or v
        return sum(v) / len(v) if v else float("nan")

    return {
        "sender_tx_pps": series(os.path.join(tmp, "ox.out"), "send"),
        "receiver_rx_pps": series(os.path.join(tmp, "oy.out"), "rcvd"),
        "receiver_data_pps": series(os.path.join(tmp, "oy.out"), "data"),
        "busy": busy_share(a, b, cpus_of(rcpu) + cpus_of(scpu)),
        "udp": udp_delta(u0, u1),
    }


def run_current(peer, secs, size, rcpu, scpu, rapp, sapp, sargs, rargs, tmp):
    rp, sp = free_port(), free_port()
    r0, r1 = cpus_of(rcpu)[:2]
    s0, s1 = cpus_of(scpu)[:2]
    rj, sj = os.path.join(tmp, "r.json"), os.path.join(tmp, "s.json")
    for f in (rj, sj):
        if os.path.exists(f):
            os.remove(f)
    rcmd = [peer, "--listen", "127.0.0.1:%d" % rp, "--cpu-receiver", str(r0), "--cpu-sender", str(r1), "--cpu-app", rapp,
            "--expect-sources", "1", "--log-level", "warn", "--quiet", "--json", rj] + shlex.split(rargs)
    scmd = [peer, "--listen", "127.0.0.1:%d" % sp, "--dest", "127.0.0.1:%d" % rp, "--cpu-receiver", str(s0),
            "--cpu-sender", str(s1), "--cpu-app", sapp, "--size", str(size), "--duration", "%gs" % secs, "--warmup", "1s",
            "--log-level", "warn", "--quiet", "--json", sj] + shlex.split(sargs)
    rlog, slog = open(os.path.join(tmp, "r.out"), "w"), open(os.path.join(tmp, "s.out"), "w")
    u0 = udp_counters()
    r = subprocess.Popen(rcmd, stdout=rlog, stderr=subprocess.STDOUT)
    time.sleep(0.3)
    s = subprocess.Popen(scmd, stdout=slog, stderr=subprocess.STDOUT)
    t0 = time.time()
    time.sleep(1.0)
    a = cpu_times()
    time.sleep(max(0.5, secs - 1.2))
    b = cpu_times()
    rss = (rss_mib(r.pid), rss_mib(s.pid))
    try:
        s.wait(timeout=secs + 120)
        r.wait(timeout=120)
    except subprocess.TimeoutExpired:
        s.kill()
        r.kill()
        s.wait()
        r.wait()
    u1 = udp_counters()
    rlog.close()
    slog.close()
    res = {"busy": busy_share(a, b, [r0, r1] + cpus_of(rapp) + [s0, s1] + cpus_of(sapp)), "udp": udp_delta(u0, u1), "rss": rss,
           "exit": (s.returncode, r.returncode), "cmd": (rcmd, scmd)}
    try:
        sd, rd = json.load(open(sj)), json.load(open(rj))
    except (OSError, ValueError) as e:
        res["error"] = str(e)
        return res
    sc, rc = sd["stats"]["counters"], rd["stats"]["counters"]
    res.update({
        "sender_confirmed_mps": sd["msgs_per_s"],
        "sender_tx_pps": sd["tx_packets_per_s"],
        "receiver_goodput_mps": rd["msgs_per_s"],
        "receiver_rx_pps": rd["rx_packets_per_s"],
        "receiver_label": rd["primary_label"],
        "retransmitted_share": sd["retransmitted_bytes_share"],
        "retransmissions_data": sc.get("retransmissions_data", 0),
        "rx_queue_full": rc.get("rx_queue_full", 0),
        "confirmations_ignored": sc.get("confirmations_ignored", 0),
        "confirm_us_p50": sd["confirm_us_p50"],
        "confirm_us_p99": sd["confirm_us_p99"],
        "tx_confirmation_packets": rc.get("tx_confirmation_packets", 0),
        "tx_messages": sd["tx_messages"],
    })
    return res


def fmt_busy(b, rate=0.0):
    """Busy share per CPU; with a rate (per second) also CPU microseconds per item."""
    if rate > 0:
        return " ".join("cpu%d %3.0f%% %.2fus" % (c, v, v / 100.0 / rate * 1e6) for c, v in b.items())
    return " ".join("cpu%d %3.0f%%" % (c, v) for c, v in b.items())


def mean(v):
    v = [x for x in v if x == x]
    return sum(v) / len(v) if v else float("nan")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--buildtype", default=os.environ.get("BUILDTYPE", "release"))
    ap.add_argument("--repeats", type=int, default=3)
    ap.add_argument("--seconds", type=float, default=8)
    ap.add_argument("--size", type=int, default=1024, help="message size of the current build (the original sends 1024)")
    ap.add_argument("--rcpu", default="2,4")
    ap.add_argument("--scpu", default="6,8")
    ap.add_argument("--rapp", default="10")
    ap.add_argument("--sapp", default="12")
    ap.add_argument("--which", choices=["both", "original", "current"], default="both")
    ap.add_argument("--current-args", default="", help="extra mdp_peer arguments of the current sender (--current-args=\"--x\")")
    ap.add_argument("--current-rargs", default="", help="extra mdp_peer arguments of the current receiver")
    ap.add_argument("--current-peer", default="", help="mdp_peer to use instead of the bench build (an experiment)")
    ap.add_argument("--label", default="")
    ap.add_argument("--out", default="")
    a = ap.parse_args()

    env = dict(os.environ, BUILDTYPE=a.buildtype)
    env.pop("BENCH_CPP_ARGS", None)
    orig = subprocess.run([os.path.join(ROOT, "tools", "build_original.sh")], env=env, check=True,
                          capture_output=True, text=True).stdout.strip().splitlines()[-1]
    cur = a.current_peer or subprocess.run([os.path.join(ROOT, "tools", "bench_build.sh")], env=env, check=True,
                                           capture_output=True, text=True).stdout.strip().splitlines()[-1]
    out = []

    def emit(s=""):
        print(s, flush=True)
        out.append(s)

    emit("# compare_original %s" % (a.label or ""))
    for line in conditions(a.buildtype, orig, cur):
        emit("  " + line)
    emit("  pinning: original receiver %s, sender %s; current receiver lib %s app %s, sender lib %s app %s" %
         (a.rcpu, a.scpu, a.rcpu, a.rapp, a.scpu, a.sapp))
    emit("  current extra args: sender [%s] receiver [%s]" % (a.current_args, a.current_rargs))
    emit()
    o_runs, c_runs = [], []
    with tempfile.TemporaryDirectory(prefix="compare-original.") as tmp:
        for i in range(a.repeats):
            if a.which in ("both", "original"):
                o = run_original(orig, a.seconds, a.rcpu, a.scpu, tmp)
                o_runs.append(o)
                emit("original #%d: sender tx %.3f Mpkt/s | receiver rx %.3f Mpkt/s, data %.3f Mpkt/s | udp rcvbuf drops %d | %s" %
                     (i + 1, o["sender_tx_pps"] / 1e6, o["receiver_rx_pps"] / 1e6, o["receiver_data_pps"] / 1e6,
                      o["udp"].get("RcvbufErrors", -1), fmt_busy(o["busy"], o["receiver_data_pps"])))
            if a.which in ("both", "current"):
                c = run_current(cur, a.seconds, a.size, a.rcpu, a.scpu, a.rapp, a.sapp, a.current_args, a.current_rargs, tmp)
                c_runs.append(c)
                if "error" in c:
                    emit("current  #%d: no summary (%s), exit %s" % (i + 1, c["error"], c["exit"]))
                    continue
                emit("current  #%d: sender confirmed %.3f M msg/s, tx %.3f Mpkt/s | receiver %s %.3f M msg/s, rx %.3f Mpkt/s "
                     "| retransmitted %.2f%% udp rcvbuf drops %d rx_queue_full %d conf_ignored %d conf p50 %.0fus p99 %.0fus "
                     "| rss receiver %.0f sender %.0f MiB | exit %s | %s" %
                     (i + 1, c["sender_confirmed_mps"] / 1e6, c["sender_tx_pps"] / 1e6, c["receiver_label"],
                      c["receiver_goodput_mps"] / 1e6, c["receiver_rx_pps"] / 1e6, 100 * c["retransmitted_share"],
                      c["udp"].get("RcvbufErrors", -1), c["rx_queue_full"], c["confirmations_ignored"], c["confirm_us_p50"],
                      c["confirm_us_p99"], c["rss"][0], c["rss"][1], c["exit"], fmt_busy(c["busy"], c["receiver_goodput_mps"])))
    emit()
    if o_runs:
        emit("original mean: sender tx %.3f Mpkt/s, receiver data %.3f Mpkt/s (n=%d)" %
             (mean([o["sender_tx_pps"] for o in o_runs]) / 1e6, mean([o["receiver_data_pps"] for o in o_runs]) / 1e6,
              len(o_runs)))
    ok = [c for c in c_runs if "error" not in c]
    if ok:
        emit("current mean:  sender confirmed %.3f M msg/s, tx %.3f Mpkt/s, receiver goodput %.3f M msg/s (n=%d)" %
             (mean([c["sender_confirmed_mps"] for c in ok]) / 1e6, mean([c["sender_tx_pps"] for c in ok]) / 1e6,
              mean([c["receiver_goodput_mps"] for c in ok]) / 1e6, len(ok)))
    if o_runs and ok:
        emit("ratio original receiver data pkt/s / current receiver goodput msg/s: %.2f" %
             (mean([o["receiver_data_pps"] for o in o_runs]) / mean([c["receiver_goodput_mps"] for c in ok])))
    path = a.out or os.path.join(ROOT, "build", "compare_original", (a.label or "run") + ".txt")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write("\n".join(out) + "\n")
    print("written: " + os.path.relpath(path, ROOT))


if __name__ == "__main__":
    main()
