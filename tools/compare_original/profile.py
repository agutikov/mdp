#!/usr/bin/env python3
"""User-space profiles of one loopback pair (original or current), per thread.

Runs the pair as tools/compare_original/run.py does (same pinning, release +
-g build: -g adds symbols and does not change the generated code), records
both processes with `perf record -e cpu_core/cycles/u --call-graph dwarf
--user-callchains` (kernel samples need perf_event_paranoid <= 1; the owner
runs `sudo sysctl kernel.perf_event_paranoid=1` for those, nothing here
changes it), and writes into build/compare_original/profile-<label>/:

  pair.perf                   perf data of both processes (side = receiver, sender)
  <side>-threads.txt          per thread: user and system CPU seconds over the
                              recorded window (/proc/<pid>/task/<tid>/stat)
  <side>-top.txt              self cost per thread and symbol (perf report)
  <side>-<thread>.folded      folded stacks of one thread
  <side>-<thread>.svg         its flame graph (rendered here, no external tool)

Usage: tools/compare_original/profile.py --which current|original [--seconds 4]
       [--current-args "..."] [--label name]
"""

import argparse
import collections
import html
import os
import re
import shlex
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import run as cmp  # noqa: E402

ROOT = cmp.ROOT
CLK = os.sysconf("SC_CLK_TCK")


def thread_times(pid):
    r = {}
    for tid in sorted(os.listdir("/proc/%d/task" % pid), key=int):
        try:
            stat = open("/proc/%d/task/%s/stat" % (pid, tid)).read()
            comm = open("/proc/%d/task/%s/comm" % (pid, tid)).read().strip()
        except OSError:
            continue
        rest = stat[stat.rindex(")") + 2:].split()
        r[int(tid)] = (comm, int(rest[11]) / CLK, int(rest[12]) / CLK)
    return r


def role_names(pid, original):
    """tid -> readable name. The original's threads are unnamed: main, receiver, sender in creation order."""
    t = thread_times(pid)
    names = {}
    if original:
        order = ["main", "receiver", "sender"]
        for i, tid in enumerate(sorted(t)):
            names[tid] = order[i] if i < len(order) else "thread%d" % i
    else:
        for tid, (comm, _, _) in t.items():
            names[tid] = comm
    return names


def simplify(sym):
    """A short frame name: template arguments and parameter lists dropped."""
    sym = sym.replace("(inlined)", "").replace("operator()", "operator_call")
    sym = re.sub(r"\[clone [^\]]*\]", "", sym)
    out, depth = [], 0
    for ch in sym:
        if ch == "<":
            depth += 1
            if depth == 1:
                out.append("<>")
            continue
        if ch == ">" and depth:
            depth -= 1
            continue
        if depth == 0:
            out.append(ch)
    sym = re.sub(r"\(.*$", "", "".join(out))
    return sym.strip().replace(";", ":") or "?"


def fold(perf_data, names):
    out = collections.defaultdict(collections.Counter)
    p = subprocess.run(["perf", "script", "-i", perf_data, "-F", "tid,ip,sym"], capture_output=True, text=True)
    tid, stack = None, []
    for line in p.stdout.splitlines() + [""]:
        if not line.strip():
            if tid in names and stack:
                out[names[tid]][";".join(reversed(stack))] += 1
            tid, stack = None, []
            continue
        if not line.startswith((" ", "\t")):
            m = re.match(r"\s*(\d+)", line)
            tid = int(m.group(1)) if m else None
            stack = []
            continue
        parts = line.strip().split(None, 1)
        stack.append(simplify(parts[1] if len(parts) > 1 else "?"))
    return out


def flame_svg(folded, title, path):
    total = sum(folded.values())
    if total == 0:
        return
    root = {"n": 0, "c": {}}
    for stack, n in folded.items():
        node = root
        node["n"] += n
        for f in stack.split(";"):
            node = node["c"].setdefault(f, {"n": 0, "c": {}})
            node["n"] += n
    width, row = 1600, 16
    rects = []
    depth_max = [0]

    def walk(node, name, x, depth):
        w = width * node["n"] / total
        if w < 0.3:
            return
        depth_max[0] = max(depth_max[0], depth)
        rects.append((x, depth, w, name, node["n"]))
        cx = x
        for k, v in sorted(node["c"].items()):
            walk(v, k, cx, depth + 1)
            cx += width * v["n"] / total

    walk(root, "all", 0.0, 0)
    height = (depth_max[0] + 3) * row
    s = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="monospace" font-size="11">' % (width, height),
         '<text x="4" y="12">%s (%d samples, user space only)</text>' % (html.escape(title), total)]
    for x, d, w, name, n in rects:
        y = height - (d + 1) * row
        hue = 20 + (hash(name) % 40)
        s.append('<g><title>%s (%d samples, %.1f%%)</title><rect x="%.1f" y="%d" width="%.1f" height="%d" fill="hsl(%d,85%%,60%%)" '
                 'stroke="white" stroke-width="0.3"/>' % (html.escape(name), n, 100.0 * n / total, x, y, w, row - 1, hue))
        if w > 40:
            s.append('<text x="%.1f" y="%d">%s</text>' % (x + 2, y + row - 4, html.escape(name[: int(w / 6.5)])))
        s.append("</g>")
    s.append("</svg>")
    with open(path, "w") as f:
        f.write("\n".join(s))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--which", choices=["original", "current"], required=True)
    ap.add_argument("--buildtype", default=os.environ.get("BUILDTYPE", "release"))
    ap.add_argument("--seconds", type=float, default=4)
    ap.add_argument("--freq", type=int, default=997)
    ap.add_argument("--size", type=int, default=1024)
    ap.add_argument("--rcpu", default="2,4")
    ap.add_argument("--scpu", default="6,8")
    ap.add_argument("--rapp", default="10")
    ap.add_argument("--sapp", default="12")
    ap.add_argument("--current-args", default="")
    ap.add_argument("--current-rargs", default="")
    ap.add_argument("--current-peer", default="")
    ap.add_argument("--label", default="")
    a = ap.parse_args()

    env = dict(os.environ, BUILDTYPE=a.buildtype, BENCH_CPP_ARGS="-g")
    script = "build_original.sh" if a.which == "original" else "bench_build.sh"
    peer = a.current_peer if (a.which == "current" and a.current_peer) else subprocess.run(
        [os.path.join(ROOT, "tools", script)], env=env, check=True, capture_output=True, text=True).stdout.strip().splitlines()[-1]
    out = os.path.join(ROOT, "build", "compare_original", "profile-" + (a.label or a.which))
    os.makedirs(out, exist_ok=True)
    total = a.seconds + 4
    rp, sp = cmp.free_port(), cmp.free_port()
    if a.which == "original":
        r = subprocess.Popen(["taskset", "-c", a.rcpu, peer, "127.0.0.1", str(rp)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.5)
        s = subprocess.Popen(["taskset", "-c", a.scpu, peer, "127.0.0.1", str(sp), "127.0.0.1", str(rp)],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        r0, r1 = cmp.cpus_of(a.rcpu)[:2]
        s0, s1 = cmp.cpus_of(a.scpu)[:2]
        r = subprocess.Popen([peer, "--listen", "127.0.0.1:%d" % rp, "--cpu-receiver", str(r0), "--cpu-sender", str(r1), "--cpu-app",
                              a.rapp, "--expect-sources", "1", "--log-level", "warn", "--quiet"] + shlex.split(a.current_rargs),
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.3)
        s = subprocess.Popen([peer, "--listen", "127.0.0.1:%d" % sp, "--dest", "127.0.0.1:%d" % rp, "--cpu-receiver", str(s0),
                              "--cpu-sender", str(s1), "--cpu-app", a.sapp, "--size", str(a.size), "--duration", "%gs" % total,
                              "--log-level", "warn", "--quiet"] + shlex.split(a.current_args),
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1.5)
    sides = {"receiver": r.pid, "sender": s.pid}
    names = {k: role_names(v, a.which == "original") for k, v in sides.items()}
    before = {k: thread_times(v) for k, v in sides.items()}
    # One session for both processes: the locked-memory budget of perf (perf_event_mlock_kb) holds one ring buffer.
    data = os.path.join(out, "pair.perf")
    rec = subprocess.Popen(["perf", "record", "-q", "-e", "cpu_core/cycles/u", "-F", str(a.freq), "--call-graph", "dwarf,16384",
                            "--user-callchains", "-p", "%d,%d" % (r.pid, s.pid), "-o", data, "--", "sleep", str(a.seconds)],
                           stdout=subprocess.DEVNULL, stderr=open(os.path.join(out, "perf.log"), "w"))
    t0 = time.time()
    rec.wait()
    window = time.time() - t0
    after = {k: thread_times(v) for k, v in sides.items()}
    if a.which == "original":
        for p in (s, r):
            p.kill()
            p.wait()
    else:
        s.wait()
        r.wait()
    for k in sides:
        lines = ["thread (tid)                user s   system s   busy share of the window (%.2f s)" % window]
        for tid, (comm, u1, s1_) in after[k].items():
            if tid not in before[k]:
                continue
            _, u0, s0_ = before[k][tid]
            du, ds = u1 - u0, s1_ - s0_
            lines.append("%-26s %7.2f   %7.2f   %5.1f%%" % ("%s (%d)" % (names[k].get(tid, comm), tid), du, ds, 100 * (du + ds) / window))
        open(os.path.join(out, k + "-threads.txt"), "w").write("\n".join(lines) + "\n")
        rep = subprocess.run(["perf", "report", "-i", data, "--pid", str(sides[k]), "--no-children", "--sort", "pid,sym", "--stdio",
                              "-g", "none", "--percent-limit", "0.4"], capture_output=True, text=True).stdout
        open(os.path.join(out, k + "-top.txt"), "w").write(rep)
        folded = fold(data, names[k])
        for thread, stacks in folded.items():
            base = os.path.join(out, "%s-%s" % (k, re.sub(r"[^\w.-]", "_", thread)))
            with open(base + ".folded", "w") as f:
                for st, n in sorted(stacks.items()):
                    f.write("%s %d\n" % (st, n))
            flame_svg(stacks, "%s %s %s" % (a.which, k, thread), base + ".svg")
        print("%s %s:" % (a.which, k))
        print(open(os.path.join(out, k + "-threads.txt")).read())
    print("written: " + os.path.relpath(out, ROOT))


if __name__ == "__main__":
    main()
