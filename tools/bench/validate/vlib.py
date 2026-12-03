"""Shared by the known-answer checks of the benchmark harness (tools/bench/validate/validate.py and tests/bench/test_validate.py).

  * the statistics the checks are judged by (a binomial bound for a configured loss, the recovered cost of a stub);
  * `Watch`: an observer that reads /proc of the processes of a run by itself, never through the runner or the collectors, so
    that what they report can be held against a second reading (CPU time, the CPUs a process is allowed and runs on);
  * the stub of known cost: a directory whose `tcp_framed` and `udp_mmsg` are the real programs, the first started with the
    responder's `--work-ns` (the harness has no sweep parameter for it, so the check puts it where the runner looks for
    the programs: `run.py --bench-dir`);
  * invoking the runner on a sweep file and reading its runs the way the report does.
"""
import json
import math
import os
import shlex
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCH = os.path.dirname(HERE)
ROOT = os.path.abspath(os.path.join(BENCH, "..", ".."))
for _p in (BENCH, os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "collect")):
    if _p not in sys.path:
        sys.path.insert(0, _p)
from lib import aggregate, spread  # noqa: E402

SWEEPS = os.path.join(HERE, "sweeps")
RUN_PY = os.path.join(BENCH, "run.py")
REPORT_PY = os.path.join(BENCH, "report.py")
TICK = os.sysconf("SC_CLK_TCK")


# ------------------------------------------------------------------------------------------------------ the host's state

def read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return None


def power():
    """(orientation_only, label): the benchmark rule of CLAUDE.md. Read, never changed."""
    ac = read("/sys/class/power_supply/ACAD/online")
    if ac is None:
        ac = next((read("/sys/class/power_supply/%s/online" % d) for d in sorted(os.listdir("/sys/class/power_supply"))
                   if (read("/sys/class/power_supply/%s/type" % d) or "") == "Mains"), None) if os.path.isdir("/sys/class/power_supply") else None
    profile = read("/sys/firmware/acpi/platform_profile")
    ok = ac == "1" and profile == "performance"
    label = "profile=%s, ac=%s" % (profile or "unreadable", {"1": "on", "0": "off"}.get(ac, "unreadable"))
    return (not ok), ("results (AC online, platform profile performance)" if ok else "ORIENTATION ONLY, %s: numbers are not results" % label)


# ------------------------------------------------------------------------------------------------------------ statistics

def binomial_bound(n, p, z):
    """Half-width of the interval of the observed fraction of n trials with probability p, z standard deviations."""
    return z * math.sqrt(p * (1 - p) / n)


def within_binomial(k, n, p, z):
    """(ok, observed fraction, lowest, highest) for k events in n trials of probability p, within z standard deviations."""
    frac = k / n if n else float("nan")
    half = binomial_bound(n, p, z) if n else float("nan")
    return (n > 0 and abs(frac - p) <= half), frac, p - half, p + half


def binomial_tail(n, p, z):
    """P(|X - n p| > z sqrt(n p (1 - p))) for X ~ Binomial(n, p), exactly (for the tests and the report: what z costs)."""
    sd = math.sqrt(n * p * (1 - p))
    lo, hi = n * p - z * sd, n * p + z * sd
    # the pmf in logs, summed over the tails
    def logpmf(k):
        return math.lgamma(n + 1) - math.lgamma(k + 1) - math.lgamma(n - k + 1) + k * math.log(p) + (n - k) * math.log1p(-p)
    total = 0.0
    for k in range(0, n + 1):
        if k < lo or k > hi:
            total += math.exp(logpmf(k))
    return total


def relative_error(measured, known):
    return (measured - known) / known


def recovered_cost(first, second, by):
    """What a harness measured as the cost added between two stub settings, in ns per request: `first` and `second` are dicts
    with the medians `cpu` (CPU of every process per request) and `rate` (requests per second); `by` is `cpu` or `rate`
    (1 / rate: the time per request of a responder that is the bottleneck)."""
    if by == "cpu":
        return second["cpu"] - first["cpu"]
    return 1e9 / second["rate"] - 1e9 / first["rate"]


def smt_siblings(cpu):
    text = read("/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list" % cpu)
    return cpulist(text) if text else {cpu}


def placement_problems(budget_text, cores, observed, runner_allowed=()):
    """What is wrong, from /proc, with where a run's processes were: [] when each process was allowed exactly the budget
    (`budget_text`, a CPU list) and only ever seen on its CPUs, the budget has `cores` CPUs none of which is another's
    hardware-thread sibling, and the runner itself is outside it. `observed` is {name: Watch record}."""
    budget = cpulist(budget_text)
    out = []
    if len(budget) != cores:
        out.append("the budget %s has %d CPUs, the sweep says %d" % (budget_text, len(budget), cores))
    for x in sorted(budget):
        if smt_siblings(x) & (budget - {x}):
            out.append("CPU %d shares its core with another CPU of the budget" % x)
    for name, rec in sorted(observed.items()):
        if {frozenset(cpulist(t)) for t in rec["allowed"]} != {frozenset(budget)}:
            out.append("%s is allowed %s, not the budget %s" % (name, ";".join(sorted(rec["allowed"])) or "(unreadable)", budget_text))
        if not rec["cpus_seen"] <= budget:
            out.append("%s was seen on CPUs %s outside the budget" % (name, sorted(rec["cpus_seen"] - budget)))
    runner = set()
    for t in runner_allowed:
        runner |= cpulist(t)
    if runner & budget:
        out.append("the runner itself may use CPUs %s of the budget" % sorted(runner & budget))
    return out


def median(v):
    return spread.median(v)


def spread_of(values, statistic="range_over_median"):
    return spread.statistic(statistic, values)


# ------------------------------------------------------------------------------------------------------------ the stub

WRAPPER = """#!/bin/sh
# Generated by tools/bench/validate: the real {exe} with a responder of known cost (--work-ns {work}{ramp}). The requester
# (the process with --dest) is started as it is. exec keeps the pid, so the runner pins and the collectors watch the program.
for a in "$@"; do
    if [ "$a" = --dest ]; then exec {real} "$@"; fi
done
exec {real} "$@" --work-ns {work}{ramp_args}
"""


def stub_dir(path, work_ns, initial_ns=0, initial_for_s=0, build_dir=None):
    """A directory holding `tcp_framed` and `udp_mmsg` for `run.py --bench-dir`: the real tcp_framed whose responder spends
    `work_ns` of CPU time on every request (the first `initial_for_s` seconds `initial_ns`), and the real udp_mmsg."""
    build = build_dir or os.path.join(ROOT, "build", "bench-release", "tools", "bench")
    os.makedirs(path, exist_ok=True)
    ramp = ", then %d ns for the first %g s" % (initial_ns, initial_for_s) if initial_ns else ""
    ramp_args = " --work-initial-ns %d --work-initial-for %gs" % (initial_ns, initial_for_s) if initial_ns else ""
    real = os.path.join(build, "tcp_framed")
    with open(os.path.join(path, "tcp_framed"), "w") as f:
        f.write(WRAPPER.format(exe="tcp_framed", work=int(work_ns), ramp=ramp, ramp_args=ramp_args, real=shlex.quote(real)))
    os.chmod(os.path.join(path, "tcp_framed"), 0o755)
    link = os.path.join(path, "udp_mmsg")
    if os.path.lexists(link):
        os.remove(link)
    os.symlink(os.path.join(build, "udp_mmsg"), link)
    return path


# ------------------------------------------------------------------------------------------------------------- the observer

def stat_fields(text):
    """Fields of /proc/PID/stat or /proc/PID/task/TID/stat counted from the last ')': {comm, utime, stime, processor}."""
    rest = text[text.rindex(")") + 2:].split()
    return {"comm": text[text.index("(") + 1:text.rindex(")")], "utime": int(rest[11]), "stime": int(rest[12]),
            "processor": int(rest[36])}


def cpulist(text):
    out = set()
    for part in (text or "").split(","):
        part = part.strip()
        if not part:
            continue
        a, _, b = part.partition("-")
        out.update(range(int(a), int(b or a) + 1))
    return out


class Watch(threading.Thread):
    """Reads /proc, on its own, for the processes of a run: those whose command line has `--json` and the marker (the runs
    directory of the invocation). Per process (named by its `--json NAME.json` file) it keeps the largest CPU time seen
    (utime + stime in clock ticks, and the scheduler's run time in ns summed over its threads), every `Cpus_allowed_list` and
    the CPUs its threads were seen on, and the mean frequency of those CPUs when sampled (khz_sum / khz_n). Samples of the stages before the program (setpriv, taskset) are skipped."""

    PRE = ("setpriv", "taskset", "ip", "stdbuf")

    def __init__(self, marker, interval=0.02):
        super().__init__(daemon=True)
        self.marker, self.interval = marker, interval
        self.stop_event = threading.Event()
        self.procs = {}  # pid -> record

    def run(self):
        while not self.stop_event.is_set():
            self.sample()
            time.sleep(self.interval)
        self.sample()

    def stop(self):
        self.stop_event.set()
        self.join(5)

    @staticmethod
    def argv_of(pid):
        try:
            with open("/proc/%d/cmdline" % pid, "rb") as f:
                raw = f.read()
        except OSError:
            return None
        return raw.decode("utf-8", "replace").split("\0")

    def sample(self):
        try:
            names = os.listdir("/proc")
        except OSError:
            return
        for d in names:
            if not d.isdigit():
                continue
            pid = int(d)
            rec = self.procs.get(pid)
            if rec is None:
                argv = self.argv_of(pid)
                if not argv or "--json" not in argv or not any(self.marker in a for a in argv):
                    continue
                path = argv[argv.index("--json") + 1]
                name = os.path.basename(path)
                name = name[:-5] if name.endswith(".json") else name
                rec = self.procs.setdefault(pid, {"name": name, "run": os.path.basename(os.path.dirname(path)), "argv": argv, "samples": 0, "ticks": 0, "sched_ns": 0, "allowed": set(),
                                                  "cpus_seen": set(), "threads": set(), "comm": None, "khz_sum": 0, "khz_n": 0})
            self.read_into(pid, rec)

    def read_into(self, pid, rec):
        try:
            st = stat_fields(open("/proc/%d/stat" % pid).read())
        except (OSError, ValueError, IndexError):
            return
        if st["comm"] in self.PRE:
            return
        rec["comm"] = st["comm"]
        rec["ticks"] = max(rec["ticks"], st["utime"] + st["stime"])
        allowed = None
        status = read("/proc/%d/status" % pid) or ""
        for line in status.splitlines():
            if line.startswith("Cpus_allowed_list:"):
                allowed = line.split(":", 1)[1].strip()
        if allowed:
            rec["allowed"].add(allowed)
        sched = 0
        try:
            tids = os.listdir("/proc/%d/task" % pid)
        except OSError:
            return
        for tid in tids:
            try:
                t = stat_fields(open("/proc/%d/task/%s/stat" % (pid, tid)).read())
                rec["cpus_seen"].add(t["processor"])
                khz = read("/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq" % t["processor"])
                if khz and khz.isdigit():
                    rec["khz_sum"] += int(khz)
                    rec["khz_n"] += 1
                rec["threads"].add((int(tid), t["comm"]))
                s = read("/proc/%d/task/%s/schedstat" % (pid, tid))
                sched += int(s.split()[0]) if s else 0
            except (OSError, ValueError, IndexError):
                continue
        rec["sched_ns"] = max(rec["sched_ns"], sched)
        rec["samples"] += 1

    def by_run(self):
        """{(run folder, name): record} of the processes seen (the last of a name when a process was restarted)."""
        out = {}
        for pid in sorted(self.procs):
            r = self.procs[pid]
            if r["samples"]:
                out[(r["run"], r["name"])] = dict(r, pid=pid)
        return out


# ------------------------------------------------------------------------------------------------------------- the runner

class Invocation:
    """One `run.py` on a sweep file, with the observer on while it runs."""

    def __init__(self, sweep, runs_dir, args=(), bench_dir=None, tag="", watch=True, env=None, timeout=3600):
        self.sweep = os.path.abspath(sweep) if os.path.exists(sweep) else sweep
        self.runs_dir = os.path.abspath(runs_dir)
        self.args = list(args)
        if bench_dir:
            self.args += ["--bench-dir", bench_dir]
        if tag:
            self.args += ["--tag", tag]
        self.timeout, self.env = timeout, env
        self.watcher = Watch(self.runs_dir) if watch else None
        self.output = ""
        self.code = None
        self.runner_allowed = set()  # the Cpus_allowed_list the runner itself had while processes of a run were alive

    def command(self):
        return [sys.executable, RUN_PY, self.sweep, "--runs-dir", self.runs_dir] + self.args

    def go(self):
        os.makedirs(self.runs_dir, exist_ok=True)
        if self.watcher:
            self.watcher.start()
        try:
            p = subprocess.Popen(self.command(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=self.env)
            out = []
            reader = threading.Thread(target=lambda: out.append(p.stdout.read()), daemon=True)
            reader.start()
            end = time.monotonic() + self.timeout
            seen = 0
            while p.poll() is None:
                if time.monotonic() > end:
                    p.kill()
                    break
                now = sum(r["samples"] for r in self.watcher.procs.values()) if self.watcher else 0
                if now > seen:  # processes of a run were sampled since the last look: the runner's pinning is the one that matters
                    for line in (read("/proc/%d/status" % p.pid) or "").splitlines():
                        if line.startswith("Cpus_allowed_list:"):
                            self.runner_allowed.add(line.split(":", 1)[1].strip())
                seen = now
                time.sleep(0.1)
            p.wait()
            reader.join(5)
            self.code, self.output = p.returncode, "".join(out)
        finally:
            if self.watcher:
                self.watcher.stop()
        return self

    @property
    def sweep_name(self):
        return os.path.basename(self.sweep)[:-5] if self.sweep.endswith(".toml") else self.sweep


def runs_of(runs_dir, sweep_name):
    """The run folders of a sweep read as the report reads them (orientation mode: the power flags are let in)."""
    return aggregate.read_sweep(runs_dir, sweep_name, True)


def record_of(runs_dir, sweep_name, folder):
    with open(os.path.join(runs_dir, sweep_name, folder, "run.json")) as f:
        return json.load(f)


def summary_of(record, name):
    for p in record["peers"]:
        if p["name"] == name:
            return p
    raise KeyError(name)


def config_of(summary):
    """library_config 'a=1;b=2' as a dict (the stub's work_* figures are in it)."""
    return dict(kv.split("=", 1) for kv in (summary.get("library_config") or "").split(";") if "=" in kv)


def table(rows, header):
    widths = [max(len(str(r[i])) for r in [header] + rows) for i in range(len(header))]
    line = lambda r: "  ".join(str(c).rjust(w) if i else str(c).ljust(w) for i, (c, w) in enumerate(zip(r, widths)))  # noqa: E731
    return [line(header)] + [line(r) for r in rows]
