#!/usr/bin/env python3
"""test_runner.py [MDP_PEER TCP_FRAMED UDP_MMSG]

The benchmark runner (tools/bench/run.py and tools/bench/lib), held without measuring anything: no assertion reads a clock
or the speed of the machine.

Orchestration, with a stand-in peer of known behaviour (tests/bench/fake_peer.py) and fake environment scripts:

  * order: runs are repeat-major, the responder of a run starts before its requester, the seed is the repeat, every
    process is pinned to the run's CPU set (the process reports its own affinity), the library histograms are switched on,
    a sanitizer-only flag is not passed to a release build;
  * layout: status.json, bench.json, plan.json, commands.txt and a log per process in runs/<sweep>/<run-id>/, which is
    git-ignored; a second invocation skips complete runs, a tag or a quick override makes other runs;
  * refusal: an environment check that differs or cannot be read refuses the run and nothing is started; the CPU scripts are
    told that power is a label unless --require-performance; rows that need the owner's environment (namespaces, physical
    hosts, heterogeneous paths) are refused with that reason; no `up` or `down` is ever run;
  * a CPU budget that is the word `unrestricted` is every CPU the runner may use, recorded as their count;
  * the power state: mains power, profile and governor read from a fake /sys: orientation_only and the loud banner unless all
    three are performance; --require-performance refuses instead;
  * the dirty flag: a temporary git repository, clean and modified: the flag and the run id;
  * cleanup: a requester that crashes, a process that hangs past the limit, SIGTERM and SIGKILL of the runner each leave no
    process behind, and an interrupted run is marked incomplete;
  * the smoke override (`--smoke`, for the tests and the suite's smoke profile): one repeat, a short window, the flag `smoke_override`, never eligible and a
    run id of its own; exclusive with `--quick`; the read-back (`--dry-run --read-back`) runs the environment's `check` commands and says `would be REFUSED`
    for a run the runner would refuse, and starts nothing
  * `--parallel N` (the suite's parallel quick pass): refused without `--quick` or `--smoke`; every run of a quick invocation carries the flag `parallel_override`, is never eligible, and an
    invocation started under `taskset -c LANE` chooses every CPU of its runs, and its own, inside the lane
  * the spread comparison of two invocations: the statistics on known numbers and the comparison of two folders.

Structure only, with the real programs (when given): a tiny loopback run of mdp_peer, tcp_framed and udp_mmsg writes
run.json and series.csv that validate, a bench section, the fingerprint with the dirty flag of the tree.
"""
import json
import os
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
RUN_PY = os.path.join(ROOT, "tools", "bench", "run.py")
FAKE = os.path.join(HERE, "fake_peer.py")
ENV_SCRIPTS = ("loopback.sh", "cpu.sh", "netns.sh", "netem.sh", "offload.sh", "sysctl.sh")

failures = []
checks = [0]


def check(cond, what):
    checks[0] += 1
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


SWEEP = """name = "fake_sweep"
description = "A sweep for the runner's self-test."
class = "reqresp"
status = "ready"
labels = ["loopback-only"]
variants = ["unoptimized"{extra_variants}]

[vary]
parameter = "outstanding"
values = [1, 2]

[pinned]
pattern = "reqresp"
size = "4KiB"
cores = 2
mtu = 9000
block_size = "4KiB"
max_message_size = "max"
checksum = "off"
buildtype = "release"

[run]
repeats = 3
warmup = "{warmup}"
duration = "{duration}"

[environment]
kind = "loopback"

[spread]
statistic = "range_over_median"
limit = "10%"
"""


class Lab:
    """A temporary directory with a sweep, fake environment scripts, a git repository and a fake /sys."""

    def __init__(self, root, extra_variants="", warmup="1s", duration="2s"):
        self.root = root
        self.runs = os.path.join(root, "runs")
        self.env = os.path.join(root, "env")
        self.state = os.path.join(root, "envstate")
        self.repo = os.path.join(root, "repo")
        self.sys = os.path.join(root, "sys")
        self.log = os.path.join(root, "fake.log")
        self.envlog = os.path.join(root, "env.log")
        self.sweep = os.path.join(root, "fake_sweep.toml")
        with open(self.sweep, "w") as f:
            f.write(SWEEP.format(extra_variants=extra_variants, warmup=warmup, duration=duration))
        os.makedirs(self.env)
        os.makedirs(self.state)
        for name in ENV_SCRIPTS:
            path = os.path.join(self.env, name)
            with open(path, "w") as f:
                f.write('#!/bin/sh\necho "$(basename "$0") $*" >> "$FAKE_ENV_LOG"\n'
                        'exit $(cat "$FAKE_ENV_STATE/$(basename "$0").exit" 2>/dev/null || echo 0)\n')
            os.chmod(path, 0o755)
        self.make_repo(dirty=False)
        self.set_power(ac=True, profile="performance", governor="performance")

    def set_exit(self, script, code):
        with open(os.path.join(self.state, script + ".exit"), "w") as f:
            f.write(str(code))

    def make_repo(self, dirty):
        os.makedirs(self.repo, exist_ok=True)
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-C", self.repo]
        if not os.path.exists(os.path.join(self.repo, ".git")):
            subprocess.run(git + ["init", "-q"], check=True)
            with open(os.path.join(self.repo, "a.txt"), "w") as f:
                f.write("one\n")
            subprocess.run(git + ["add", "a.txt"], check=True)
            subprocess.run(git + ["commit", "-q", "-m", "one"], check=True)
        with open(os.path.join(self.repo, "a.txt"), "w") as f:
            f.write("two\n" if dirty else "one\n")

    def set_power(self, ac, profile, governor):
        def put(rel, text):
            path = os.path.join(self.sys, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w") as f:
                f.write(text + "\n")
        put("class/power_supply/AC/online", "1" if ac else "0")
        put("class/power_supply/AC/type", "Mains")
        put("firmware/acpi/platform_profile", profile)
        for c in range(os.cpu_count() or 1):
            put("devices/system/cpu/cpu%d/cpufreq/scaling_governor" % c, governor)

    def env_vars(self, **extra):
        e = dict(os.environ, FAKE_LOG=self.log, FAKE_ENV_LOG=self.envlog, FAKE_ENV_STATE=self.state, MDP_ENV_SYS=self.sys, FAKE_SECONDS="0.3")
        e.update(extra)
        return e

    def args(self, *more, sweep=None):
        return [sys.executable, RUN_PY, sweep or self.sweep, "--peer", FAKE, "--no-record", "--no-build", "--runs-dir", self.runs,
                "--env-dir", self.env, "--repo", self.repo, "--grace", "6", "--noise-seconds", "0.05"] + list(more)

    def run(self, *more, sweep=None, timeout=180, **env):
        return subprocess.run(self.args(*more, sweep=sweep), env=self.env_vars(**env), capture_output=True, text=True, timeout=timeout)

    def popen(self, *more, **env):
        return subprocess.Popen(self.args(*more), env=self.env_vars(**env), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def starts(self):
        out = []
        try:
            with open(self.log) as f:
                for line in f:
                    p = line.split()
                    out.append({"role": p[1], "pid": int(p[2][4:]), "cpus": p[3][5:], "t": float(p[4][2:]), "args": line.split("args=", 1)[1].strip()})
        except OSError:
            pass
        return out

    def run_dirs(self):
        base = os.path.join(self.runs, "fake_sweep")
        if not os.path.isdir(base):
            return []
        return sorted(d for d in os.listdir(base) if os.path.exists(os.path.join(base, d, "status.json")))

    def doc(self, rid, name):
        with open(os.path.join(self.runs, "fake_sweep", rid, name)) as f:
            return json.load(f)


def alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    try:
        with open("/proc/%d/stat" % pid) as f:
            return f.read().rsplit(")", 1)[1].split()[0] != "Z"
    except OSError:
        return False


def all_dead(pids, wait=5.0):
    end = time.monotonic() + wait
    while time.monotonic() < end:
        if not any(alive(p) for p in pids):
            return True
        time.sleep(0.05)
    return not any(alive(p) for p in pids)


def fresh(tmp, name, **kw):
    d = os.path.join(tmp, name)
    os.makedirs(d)
    return Lab(d, **kw)


# --------------------------------------------------------------------------------------------------- orchestration

def test_order_layout_resume(tmp):
    lab = fresh(tmp, "order")
    r = lab.run()
    check(r.returncode == 0, "a sweep of the fake peer runs to the end (exit %d): %s" % (r.returncode, r.stdout[-400:] + r.stderr[-400:]))
    dirs = lab.run_dirs()
    check(len(dirs) == 6, "2 points x 1 variant x 3 repeats = 6 runs, got %d" % len(dirs))
    starts = lab.starts()
    check(len(starts) == 12, "two processes per run, got %d" % len(starts))
    # responder before requester in every run, and the runs are repeat-major (point 1, point 2, then repeat 2 ...)
    check([s["role"] for s in starts] == ["resp", "req"] * 6, "the responder starts before the requester: %s" % [s["role"] for s in starts])
    seeds = [int(s["args"].split("--seed ")[1].split()[0]) for s in starts if s["role"] == "req"]
    check(seeds == [1, 1, 2, 2, 3, 3], "the seed is the repeat number and the order repeat-major: %s" % seeds)
    outs = [int(s["args"].split("--outstanding ")[1].split()[0]) for s in starts if s["role"] == "req"]
    check(outs == [1, 2, 1, 2, 1, 2], "the points of a repeat in file order: %s" % outs)
    cpus = {s["cpus"] for s in starts}
    check(len(cpus) == 1 and len(next(iter(cpus)).split(",")) == 2, "every process is pinned to the same two CPUs: %s" % cpus)
    for s in starts:
        check("latency_histograms=true" in s["args"] and "recovery_histograms=true" in s["args"], "the library histograms are asked for: " + s["args"][:120])
        check("--rss-slack" not in s["args"], "no sanitizer-only flag on a release build")
    rid = dirs[0]
    base = os.path.join(lab.runs, "fake_sweep", rid)
    for name in ("status.json", "bench.json", "plan.json", "commands.txt", "resp.log", "req.log"):
        check(os.path.exists(os.path.join(base, name)), "%s exists in the run folder" % name)
    st = lab.doc(rid, "status.json")
    check(st["state"] == "complete", "the state of a finished run is complete")
    b = lab.doc(rid, "bench.json")
    from lib import hostenv
    check(b["cpus"] == next(iter(cpus)) and {tuple(hostenv.parse_cpulist(v)) for v in b["placement"].values()} == {tuple(hostenv.parse_cpulist(b["cpus"]))},
          "bench.json says where the processes were pinned and read it from /proc: %s" % b["placement"])
    check(b["sweep"] == "fake_sweep" and b["variant"] == "unoptimized" and b["parameter"] == "outstanding" and b["quick"] is None, "bench.json names the run")
    check(rid.startswith("unoptimized.outstanding=1.r1."), "the run id reads variant, value, repeat: " + rid)
    cmd = open(os.path.join(base, "commands.txt")).read()
    check("setpriv --pdeathsig KILL taskset -c " in cmd, "commands.txt has the pinning and the parent-death signal")
    ignored = subprocess.run(["git", "-C", ROOT, "check-ignore", "-q", "runs/fake_sweep/x/run.json"]).returncode == 0
    check(ignored, "runs/ is git-ignored")
    calls = open(lab.envlog).read().splitlines()
    check(calls and all(" check" in c or c.endswith("check") for c in calls), "only `check` of the environment scripts was ever run: %s" % calls[:3])
    check(any("--governor any --profile any --no-ac" in c for c in calls), "the CPU scripts are told that power is a label: %s" % calls[:2])
    check(any("--app-cpu" in c for c in calls if c.startswith("cpu.sh")), "cpu.sh is asked whether the pinned CPUs are online")
    # a second invocation finds every run complete and starts nothing
    n = len(lab.starts())
    r2 = lab.run()
    check(r2.returncode == 0 and r2.stdout.count("skipped, already complete") == 6 and len(lab.starts()) == n, "a second invocation skips the complete runs: " + r2.stdout[-300:])
    # a tag makes other runs of the same tree; a quick override too, and says so
    r3 = lab.run("--tag", "second")
    check(len(lab.run_dirs()) == 12 and len(lab.starts()) == n + 12, "a tag names another invocation: %d run folders" % len(lab.run_dirs()))
    r4 = lab.run("--quick", "--only", "repeat=1", "--only", "value=1")
    check("QUICK override" in r4.stdout, "the quick override is announced")
    quick = [d for d in lab.run_dirs() if lab.doc(d, "bench.json")["quick"]]
    check(len(quick) == 1, "a quick run is a run of its own: %d" % len(quick))
    qb = lab.doc(quick[0], "bench.json")
    check(qb["quick"]["duration_s"] == 1.0 and qb["duration_s"] == 1.0 and any(f["flag"] == "quick_override" for f in qb["flags"]) and not qb["eligible"],
          "a quick run records its override, is flagged and is not eligible: %s" % qb["flags"])
    # --only
    r5 = lab.run("--only", "variant=nothing")
    check("no run selected" in r5.stdout, "--only with no match selects nothing")
    # dry run starts nothing and prints the commands
    n = len(lab.starts())
    r6 = lab.run("--dry-run", "--tag", "dry")
    check(r6.returncode == 0 and len(lab.starts()) == n and "taskset -c" in r6.stdout and "check    " in r6.stdout.replace("  check  ", "check    "), "--dry-run prints the commands and starts nothing")
    check(not [d for d in lab.run_dirs() if d.endswith("dry")], "--dry-run writes no run folder")


def test_refusals(tmp):
    lab = fresh(tmp, "refuse")
    lab.set_exit("loopback.sh", 1)
    r = lab.run("--only", "repeat=1")
    check(r.returncode == 3 and r.stdout.count("REFUSED") == 2, "a check that differs refuses every run, exit 3: %s" % r.stdout[-400:])
    check(lab.starts() == [], "a refused run starts nothing")
    st = lab.doc(lab.run_dirs()[0], "status.json")
    check(st["state"] == "refused" and "loopback.sh" in st["reason"] and "differs" in st["reason"], "the reason names the check: %s" % st["reason"])
    lab.set_exit("loopback.sh", 3)
    r = lab.run("--only", "repeat=1")
    check(r.returncode == 3 and "unavailable" in r.stdout and lab.starts() == [], "a check that cannot be read refuses the run: " + r.stdout[-300:])
    lab.set_exit("loopback.sh", 0)
    r = lab.run("--only", "repeat=1", "--only", "value=1")
    check(r.returncode == 0 and len(lab.starts()) == 2, "a refused run is run when the environment holds again (refusals are not complete runs)")
    # strict power: the CPU scripts get no relaxation
    open(lab.envlog, "w").close()
    lab.run("--only", "repeat=1", "--only", "value=1", "--tag", "strict", "--require-performance")
    calls = open(lab.envlog).read()
    check("--governor any" not in calls and "--no-ac" not in calls, "--require-performance does not relax the CPU scripts: " + calls[:200])
    # the committed rows that need the owner's environment
    nets = os.path.join(ROOT, "tools", "bench", "sweeps", "reqresp_outstanding_netns.toml")
    only = ["--only", "variant=unoptimized", "--only", "value=1", "--only", "repeat=1"]
    started = len(lab.starts())
    r = lab.run(*only, sweep=nets)
    check(r.returncode == 3 and "needs owner environment" in r.stdout and "root" in r.stdout, "a namespace row needs the owner's environment (and root): " + r.stdout[-400:])
    lab.set_exit("netns.sh", 1)
    r = lab.run(*only, sweep=nets, **{"MDP_BENCH_ASSUME_ROOT": "1"})
    check("needs owner environment" in r.stdout and "netns.sh" in r.stdout and "differs" in r.stdout, "a namespace check that differs refuses the row naming the script: " + r.stdout[-400:])
    check(len(lab.starts()) == started, "no process of a refused namespace row")
    calls = open(lab.envlog).read().splitlines()
    check(not any(c.split()[-1] in ("up", "down") for c in calls), "the runner never runs `up` or `down`")
    phys = os.path.join(ROOT, "tools", "bench", "sweeps", "reqresp_outstanding_physical.toml")
    r = lab.run("--only", "repeat=1", "--only", "value=1", "--only", "variant=unoptimized", sweep=phys)
    check("REFUSED" in r.stdout and "hosts are the owner's" in r.stdout, "a physical row is refused: " + r.stdout[-300:])
    het = os.path.join(ROOT, "tools", "bench", "sweeps", "reqresp_heterogeneous.toml")
    r = lab.run("--only", "repeat=1", sweep=het)
    check("REFUSED" in r.stdout and "needs owner environment" in r.stdout, "a heterogeneous row is refused: " + r.stdout[-300:])


def test_smoke_readback(tmp):
    lab = fresh(tmp, "smoke")
    r = lab.run("--smoke")
    dirs = lab.run_dirs()
    check(r.returncode == 0 and len(dirs) == 2 and "SMOKE override" in r.stdout, "--smoke takes one repeat of each point and says so (exit %d): %s" % (r.returncode, r.stdout[-300:]))
    b = lab.doc(dirs[0], "bench.json")
    flags = [f["flag"] for f in b["flags"]]
    check(b["quick"] == {"duration_s": 1.0, "warmup_s": 0.5, "repeats": 1} and b["duration_s"] == 1.0 and b["warmup_s"] == 0.5, "the override is recorded: %s" % b["quick"])
    check("smoke_override" in flags and "quick_override" not in flags and b["eligible"] is False, "a smoke run is flagged and never eligible: %s" % flags)
    smoke_ids = set(dirs)
    lab.run("--quick", "--only", "repeat=1")
    check(not (set(lab.run_dirs()) - smoke_ids) & smoke_ids and len(lab.run_dirs()) == 4, "a smoke run and a quick run of a point are two runs")
    r = lab.run("--smoke", "--quick")
    check(r.returncode == 2 and "exclusive" in r.stderr, "--smoke and --quick are exclusive")
    r = lab.run("--read-back")
    check(r.returncode == 2 and "--dry-run" in r.stderr, "--read-back goes with --dry-run")
    started = len(lab.starts())
    open(lab.envlog, "w").close()
    r = lab.run("--dry-run", "--read-back", "--only", "repeat=1", "--only", "value=1", "--tag", "readback")
    calls = open(lab.envlog).read().splitlines()
    check(r.returncode == 0 and "read-back: every check holds" in r.stdout and "REFUSED" not in r.stdout and calls and all(c.endswith(" check") for c in calls),
          "the read-back runs `check` of the environment scripts only: %s" % calls)
    lab.set_exit("loopback.sh", 1)
    r = lab.run("--dry-run", "--read-back", "--only", "repeat=1", "--only", "value=1", "--tag", "readback")
    check(r.returncode == 0 and "would be REFUSED: environment check failed: tools/env/loopback.sh" in r.stdout and "differs" in r.stdout, "a check that differs is `would be REFUSED` with the script named: " + r.stdout[-300:])
    r = lab.run("--dry-run", "--only", "repeat=1", "--only", "value=1", "--tag", "readback")
    check("REFUSED" not in r.stdout and len(lab.starts()) == started, "without --read-back a dry run reads nothing and starts nothing")


def test_unrestricted(tmp):
    """A budget that is the word `unrestricted` is every CPU the runner may use, as a count in the record (it was a TypeError)."""
    lab = fresh(tmp, "unrestricted")
    with open(lab.sweep) as f:
        text = f.read()
    assert "cores = 2" in text
    with open(lab.sweep, "w") as f:
        f.write(text.replace("cores = 2", 'cores = "unrestricted"'))
    n = len(os.sched_getaffinity(0))
    r = lab.run("--dry-run", "--only", "repeat=1", "--only", "value=1")
    check(r.returncode == 0 and "(budget %d)" % n in r.stdout, "dry run: the budget is the %d CPUs the runner may use: %s" % (n, r.stdout[-300:] + r.stderr[-300:]))
    r = lab.run("--only", "repeat=1", "--only", "value=1")
    check(r.returncode == 0 and len(lab.starts()) == 2, "the point runs, two processes: exit %d %s" % (r.returncode, r.stderr[-300:]))
    if lab.run_dirs():
        b = lab.doc(lab.run_dirs()[0], "bench.json")
        check(b["cpu_budget"] == n and isinstance(b["cpu_budget"], int), "the record's budget is the count: %r" % b["cpu_budget"])
        got = lab.starts()[0]["cpus"] if lab.starts() else ""
        check(len(hostenv_parse(got)) == n, "every process is pinned to all %d CPUs: %s" % (n, got))


def test_parallel_lane(tmp):
    """`--parallel N` is recorded as a flag; an invocation under `taskset -c LANE` keeps every process of its runs (and the runner) inside the lane."""
    cpus = sorted(os.sched_getaffinity(0))
    if len(cpus) < 4:
        print("SKIPPED (the lane test): a lane of 4 CPUs (a budget of 2 and one for the runner) needs 4 CPUs, this host has %d" % len(cpus))
        return
    lab = fresh(tmp, "lane")
    only = ["--only", "repeat=1", "--only", "value=1"]
    r = lab.run("--parallel", "2", *only)
    check(r.returncode == 2 and "--quick or --smoke" in r.stderr and not lab.run_dirs(), "--parallel above 1 without --quick or --smoke is refused (exit %d)" % r.returncode)
    lane = cpus[-4:]
    text = ",".join(str(c) for c in lane)
    p = subprocess.run(["taskset", "-c", text] + lab.args("--quick", "--parallel", "2", *only), env=lab.env_vars(), capture_output=True, text=True, timeout=180)
    check(p.returncode == 0, "a parallel quick invocation runs (exit %d): %s" % (p.returncode, (p.stdout + p.stderr)[-300:]))
    dirs = lab.run_dirs()
    check(len(dirs) == 1, "one run: %d" % len(dirs))
    if dirs:
        b = lab.doc(dirs[0], "bench.json")
        flags = [f["flag"] for f in b["flags"]]
        check("parallel_override" in flags and "quick_override" in flags and not b["eligible"], "the run is flagged parallel_override and quick_override and is not eligible: %s" % flags)
        got = {c for s_ in lab.starts() for c in hostenv_parse(s_["cpus"])}
        check(got and got <= set(lane), "every process was pinned inside the lane %s: %s" % (text, sorted(got)))
        check(set(hostenv_parse(b["cpus"])) <= set(lane), "bench.json's CPUs are inside the lane: %s" % b["cpus"])


def test_parallel_overcommit(tmp):
    """A parallel quick invocation in a lane narrower than the CPU budget runs anyway, its processes sharing the lane's CPUs, and says so (flag `cpu_overcommit`); the same
    mask without `--parallel` is refused, as it always was."""
    from lib import hostenv
    cpus = sorted(os.sched_getaffinity(0))
    pick, notes, runner = hostenv.choose_cpus(4, set(cpus[:2]), overcommit=True)
    check(pick == cpus[:2] and runner is None and notes and notes[-1].startswith("overcommitted: the CPU budget is 4 and the CPUs this run may use are 2"),
          "choose_cpus with overcommit gives every CPU it may use and says so: %s %s" % (pick, notes))
    check(hostenv.choose_cpus(4, set(cpus[:2]))[0] is None and hostenv.choose_cpus(2, set(cpus[:2]), overcommit=True)[0] == cpus[:2] and not any(
        n.startswith("overcommitted") for n in hostenv.choose_cpus(2, set(cpus[:2]), overcommit=True)[1]), "without overcommit too few CPUs are refused; enough CPUs are no overcommit")
    lab = fresh(tmp, "overcommit")
    only = ["--only", "repeat=1", "--only", "value=1"]
    lane = str(cpus[-1])
    p = subprocess.run(["taskset", "-c", lane] + lab.args("--quick", *only), env=lab.env_vars(), capture_output=True, text=True, timeout=180)
    check(p.returncode != 0 and not any(lab.doc(d, "status.json")["state"] == "complete" for d in lab.run_dirs()), "one CPU for a budget of 2 is refused without --parallel (exit %d)" % p.returncode)
    lab = fresh(tmp, "overcommit2")
    p = subprocess.run(["taskset", "-c", lane] + lab.args("--quick", "--parallel", "2", *only), env=lab.env_vars(), capture_output=True, text=True, timeout=180)
    check(p.returncode == 0, "the same lane with --parallel runs (exit %d): %s" % (p.returncode, (p.stdout + p.stderr)[-300:]))
    dirs = lab.run_dirs()
    if dirs:
        b = lab.doc(dirs[0], "bench.json")
        flags = [f["flag"] for f in b["flags"]]
        check("cpu_overcommit" in flags and "parallel_override" in flags and not b["eligible"] and b["cpus"] == lane, "the run is flagged cpu_overcommit, runs on the one CPU and is not eligible: %s %s" % (flags, b["cpus"]))
    else:
        check(False, "the overcommitted run left a folder")


def hostenv_parse(text):
    from lib import hostenv
    return hostenv.parse_cpulist(text)


def test_original_window(tmp):
    """The original prints one rate line per second and the runner keeps the lines after the dropped ones: whatever the window, the run lasts for at least one kept line. Counted from the
    lines the original prints (one at the start, one at each full second until it is killed), no clock."""
    from lib import runner
    line = "send: %.6fM pps 600.000MiB/s,   600000   0.600GiB;  rcvd: 0.007000M pps   5.001MiB/s,     7000   0.005GiB;  data: 0.600000M pps 595.000MiB/s,   600000   0.581GiB\n"
    for name, run in (("quick", {"warmup_s": runner.QUICK["warmup_s"], "duration_s": runner.QUICK["duration_s"]}), ("smoke", {"warmup_s": runner.SMOKE["warmup_s"], "duration_s": runner.SMOKE["duration_s"]}),
                      ("full", {"warmup_s": 2.0, "duration_s": 20.0}), ("long warm-up", {"warmup_s": 5.0, "duration_s": 6.0})):
        kill_at = runner.original_kill_at(run)
        printed = int(kill_at) + 1
        check(kill_at >= run["duration_s"] and printed - runner.original_dropped_lines(run) >= 1, "%s window: killed at %g s, %d lines printed, %d dropped: one line is kept" % (name, kill_at, printed, runner.original_dropped_lines(run)))
        d = os.path.join(tmp, "orig-" + name.replace(" ", "-"))
        os.makedirs(d)
        for n in ("req", "resp"):
            with open(os.path.join(d, n + ".log"), "w") as f:
                f.write("sizeof(endpoint) = 28\n")
                for i in range(printed):
                    f.write(line % (0.0 if i == 0 else 0.6))
        try:
            runner.Runner.finish_original(None, run, d, None)
            res = json.load(open(os.path.join(d, "result.json")))
            check(res["sender_tx_pps_lines"] == printed - runner.original_dropped_lines(run) and abs(res["sender_tx_pps"] - 600000) < 1, "%s window: the kept lines are the mean rate: %s" % (name, res))
        except runner.RunError as e:
            check(False, "%s window: finish_original raised %s" % (name, e))
    check(runner.original_kill_at({"warmup_s": 2.0, "duration_s": 20.0}) == 20.0, "a window longer than the lines need is the duration, as before")


def test_power(tmp):
    lab = fresh(tmp, "power")
    only = ["--only", "repeat=1", "--only", "value=1"]
    r = lab.run(*only)
    b = lab.doc(lab.run_dirs()[0], "bench.json")
    check(not b["orientation_only"] and b["orientation_reasons"] == [] and "ORIENTATION ONLY" not in r.stdout, "mains power, performance, performance: a measurement host")
    check(not any(f["flag"] == "power_state" for f in b["flags"]), "no power flag on a measurement host")
    lab.set_power(ac=True, profile="balanced", governor="performance")
    r = lab.run(*only, "--tag", "b")
    d = [x for x in lab.run_dirs() if x not in (lab.run_dirs()[0],)][-1]
    bs = [lab.doc(x, "bench.json") for x in lab.run_dirs()]
    ob = [x for x in bs if x["orientation_only"]]
    check(len(ob) == 1 and "balanced" in " ".join(ob[0]["orientation_reasons"]), "profile balanced: the run is orientation only, with the reason")
    check("ORIENTATION ONLY" in r.stdout and r.stdout.count("ORIENTATION ONLY") >= 3, "the runner prints it loudly: " + r.stdout[:300])
    check(any(f["flag"] == "power_state" and f["category"] == "governor" for f in ob[0]["flags"]) and not ob[0]["eligible"], "orientation only runs are flagged and not eligible")
    lab.set_power(ac=False, profile="performance", governor="performance")
    lab.run(*only, "--tag", "c")
    reasons = [x["orientation_reasons"] for x in (lab.doc(d, "bench.json") for d in lab.run_dirs()) if x["orientation_only"]]
    check(any("battery" in " ".join(rs) for rs in reasons), "AC offline is a reason: %s" % reasons)
    lab.set_power(ac=True, profile="performance", governor="powersave")
    lab.run(*only, "--tag", "d")
    reasons = [x["orientation_reasons"] for x in (lab.doc(d, "bench.json") for d in lab.run_dirs()) if x["orientation_only"]]
    check(any("governor" in " ".join(rs) for rs in reasons), "the governor of the run's CPUs is a reason: %s" % reasons)
    before = len(lab.starts())
    r = lab.run(*only, "--tag", "e", "--require-performance")
    check(r.returncode == 3 and "REFUSED" in r.stdout and "--require-performance" in r.stdout and len(lab.starts()) == before, "--require-performance refuses instead of labelling: " + r.stdout[-300:])
    with open(os.path.join(lab.sys, "firmware/acpi/platform_profile")) as f:
        check(f.read().strip() == "performance", "the runner never writes the profile")


def test_dirty(tmp):
    lab = fresh(tmp, "dirty")
    only = ["--only", "repeat=1", "--only", "value=1"]
    lab.run(*only)
    lab.make_repo(dirty=True)
    lab.run(*only)
    dirs = lab.run_dirs()
    check(len(dirs) == 2, "a dirty tree is another run of the same point: %s" % dirs)
    flags = [{f["flag"] for f in lab.doc(d, "bench.json")["flags"]} for d in dirs]
    check(sum("dirty_tree" in f for f in flags) == 1, "only the dirty tree's run is flagged: %s" % flags)
    dirty = [d for d, f in zip(dirs, flags) if "dirty_tree" in f][0]
    b = lab.doc(dirty, "bench.json")
    check(any(f["flag"] == "dirty_tree" and f["category"] == "clean_tree" for f in b["flags"]), "the flag is in the clean_tree class")
    lab.make_repo(dirty=False)
    lab.run(*only)
    check(len(lab.run_dirs()) == 2, "the clean tree's run is found again (complete): %s" % lab.run_dirs())


def test_cleanup(tmp):
    lab = fresh(tmp, "cleanup")
    only = ["--only", "repeat=1", "--only", "value=1"]
    r = lab.run(*only, FAKE_MODE="crash")
    pids = [s["pid"] for s in lab.starts()]
    st = lab.doc(lab.run_dirs()[0], "status.json")
    check(r.returncode == 1 and st["state"] == "failed" and "status 3" in st["reason"], "a crashed requester fails the run: %s / %s" % (r.returncode, st))
    check(len(pids) == 2 and all_dead(pids), "the responder of a failed run is killed")
    # a hang past the limit
    lab2 = fresh(tmp, "hang")
    r = lab2.run(*only, "--grace", "1", FAKE_MODE="hang")
    pids = [s["pid"] for s in lab2.starts()]
    st = lab2.doc(lab2.run_dirs()[0], "status.json")
    check(r.returncode == 1 and st["state"] == "failed" and "timeout" in st["reason"], "a hung run is declared stuck: %s" % st)
    check(len(pids) == 2 and all_dead(pids), "a stuck run's processes are killed")
    # SIGTERM of the runner
    lab3 = fresh(tmp, "term")
    p = lab3.popen(*only, FAKE_MODE="hang", FAKE_SECONDS="1000")
    end = time.monotonic() + 30
    while len(lab3.starts()) < 2 and time.monotonic() < end:
        time.sleep(0.05)
    pids = [s["pid"] for s in lab3.starts()]
    check(len(pids) == 2, "both processes of the run started")
    p.send_signal(signal.SIGTERM)
    out, _ = p.communicate(timeout=30)
    check(p.returncode == 130, "SIGTERM ends the runner with 130, got %s: %s" % (p.returncode, out[-200:]))
    check(all_dead(pids), "SIGTERM of the runner leaves no process")
    st = lab3.doc(lab3.run_dirs()[0], "status.json")
    check(st["state"] == "incomplete", "the interrupted run is marked incomplete: %s" % st)
    # SIGKILL of the runner: the kernel kills the children (parent-death signal)
    lab4 = fresh(tmp, "kill")
    p = lab4.popen(*only, FAKE_MODE="hang", FAKE_SECONDS="1000")
    end = time.monotonic() + 30
    while len(lab4.starts()) < 2 and time.monotonic() < end:
        time.sleep(0.05)
    pids = [s["pid"] for s in lab4.starts()]
    check(len(pids) == 2, "both processes of the run started (kill case)")
    p.kill()
    p.wait()
    check(all_dead(pids, 10), "SIGKILL of the runner leaves no process: %s" % [q for q in pids if alive(q)])
    rd = lab4.run_dirs()[0]
    sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
    from lib import store
    check(store.state_of(os.path.join(lab4.runs, "fake_sweep", rd)) == "incomplete", "a run left `running` by a runner that is gone is incomplete")
    r = lab4.run(*only, FAKE_MODE="ok")
    check(r.returncode == 0 and lab4.doc(lab4.run_dirs()[0], "status.json")["state"] == "complete", "an incomplete run is run again: " + r.stdout[-200:])


def test_spread(tmp):
    from lib import spread
    check(abs(spread.statistic("range_over_median", [90, 100, 110]) - 0.2) < 1e-12, "range over median of 90, 100, 110 is 0.2")
    check(abs(spread.statistic("iqr_over_median", [1, 2, 3, 4, 5]) - 0.667) < 1e-3, "iqr over median of 1..5 is 2/3")
    check(spread.statistic("range_over_median", [5]) is None, "one value has no spread")
    check(spread.median([4, 1, 3, 2]) == 2.5, "median of an even count")

    def invocation(name, rates):
        base = os.path.join(tmp, name, "sweep")
        for variant, value, repeat, rate in rates:
            d = os.path.join(base, "%s.%s.r%d" % (variant, value, repeat))
            os.makedirs(d)
            with open(os.path.join(d, "status.json"), "w") as f:
                json.dump({"state": "complete"}, f)
            peers = [{"name": "req", "summary": {"role": "both", "msgs_per_s": rate}}, {"name": "resp", "summary": {"role": "receiver", "msgs_per_s": rate}}]
            with open(os.path.join(d, "run.json"), "w") as f:
                json.dump({"peers": peers, "bench": {"variant": variant, "value": value, "repeat": repeat, "orientation_only": True, "eligible": False}}, f)
        return base
    a = invocation("A", [("v", 1, 1, 100), ("v", 1, 2, 102), ("v", 1, 3, 98), ("v", 2, 1, 200), ("v", 2, 2, 210), ("v", 2, 3, 205)])
    b = invocation("B", [("v", 1, 1, 101), ("v", 1, 2, 99), ("v", 1, 3, 100), ("v", 2, 1, 150), ("v", 2, 2, 152), ("v", 2, 3, 151)])
    lines, ok = spread.compare(a, b, "range_over_median", 10.0)
    check(not ok and any("EXCEEDS" in l for l in lines) and any("within" in l for l in lines), "two invocations that differ by a third at one point do not agree: %s" % lines)
    lines, ok = spread.compare(a, a, "range_over_median", 10.0)
    check(ok, "an invocation agrees with itself")


# --------------------------------------------------------------------------------------------- the real programs

def real_sweep(lab, native):
    with open(lab.sweep, "w") as f:
        f.write(SWEEP.format(extra_variants=', "tcp_framed", "udp_mmsg"' if native else "", warmup="500ms", duration="1s"))


def test_real(tmp, peer, tcp_framed, udp_mmsg):
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import validate_run
    lab = fresh(tmp, "real")
    real_sweep(lab, True)
    lab.make_repo(dirty=True)
    bench_dir = os.path.dirname(tcp_framed)
    args = [sys.executable, RUN_PY, lab.sweep, "--peer", peer, "--bench-dir", bench_dir, "--no-build", "--runs-dir", lab.runs, "--env-dir", lab.env,
            "--repo", lab.repo, "--only", "repeat=1", "--only", "value=4", "--noise-seconds", "0.05"]
    lab.set_power(ac=True, profile="performance", governor="performance")
    args[args.index("value=4")] = "value=2"
    r = subprocess.run(args, env=lab.env_vars(), capture_output=True, text=True, timeout=240)
    print(r.stdout[-1500:])
    dirs = lab.run_dirs()
    check(len(dirs) == 3 and r.returncode == 0, "a tiny loopback run of mdp_peer, tcp_framed and udp_mmsg completes (exit %d): %s" % (r.returncode, r.stdout[-600:] + r.stderr[-600:]))
    for d in dirs:
        base = os.path.join(lab.runs, "fake_sweep", d)
        errors = validate_run.validate(base)
        check(errors == [], "%s: run.json and series.csv validate: %s" % (d, errors[:2]))
        with open(os.path.join(base, "run.json")) as f:
            rec = json.load(f)
        b = rec.get("bench")
        check(b is not None and b["run_id"] == d and b["cpu_budget"] == 2, "%s: the record carries the bench section" % d)
        check(rec["fingerprint"]["git"]["dirty"] is True, "%s: the fingerprint flags the dirty tree" % d)
        check(any(f["flag"] == "dirty_tree" for f in b["flags"]), "%s: the dirty tree is a flag of the run" % d)
        cmds = open(os.path.join(base, "commands.txt")).read()
        if d.startswith("unoptimized"):
            from lib import execute
            check(("--rss-slack" in cmds) == execute.sanitizer_build(os.path.abspath(peer)), "%s: --rss-slack is passed to a sanitizer build and to no other" % d)
        names = [p["name"] for p in rec["peers"]]
        check(names == ["req", "resp"] or sorted(names) == ["req", "resp"], "%s: the peers of the record are the run's processes: %s" % (d, names))
        for p in rec["peers"]:
            check(p["collectors"].get("available", True) is not False, "%s/%s: collectors were attached" % (d, p["name"]))
        check(os.path.exists(os.path.join(base, "series.csv")) and rec["series"]["rows"] > 0, "%s: the series has rows" % d)
        from lib import hostenv
        check({tuple(hostenv.parse_cpulist(v)) for v in b["placement"].values()} == {tuple(hostenv.parse_cpulist(b["cpus"]))}, "%s: placement read back" % d)


def test_broken(tmp, peer):
    """A peer that corrupts what it sends gives a run whose verdicts fail: flagged and ineligible, the record still written."""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import validate_run
    lab = fresh(tmp, "broken")
    real_sweep(lab, False)
    peer = os.path.abspath(peer)
    wrapper = os.path.join(lab.root, "broken_peer.sh")
    with open(wrapper, "w") as f:
        f.write('#!/bin/sh\ncase " $* " in *" --evaluate "*) exec "%s" "$@" ;; esac\nexec "%s" "$@" --corrupt-rate 0.05 --corrupt-min-size 100\n' % (peer, peer))
    os.chmod(wrapper, 0o755)
    r = subprocess.run([sys.executable, RUN_PY, lab.sweep, "--peer", wrapper, "--no-build", "--runs-dir", lab.runs, "--env-dir", lab.env, "--repo", lab.repo,
                        "--only", "repeat=1", "--only", "value=2", "--noise-seconds", "0.05"], env=lab.env_vars(), capture_output=True, text=True, timeout=240)
    dirs = lab.run_dirs()
    check(len(dirs) == 1 and r.returncode == 0, "a run of a corrupting peer is a complete run (exit %d): %s" % (r.returncode, r.stdout[-400:]))
    if dirs:
        base = os.path.join(lab.runs, "fake_sweep", dirs[0])
        b = lab.doc(dirs[0], "bench.json")
        check(any(f["flag"] == "verdict_failed" and "integrity" in f["detail"] for f in b["flags"]) and not b["eligible"], "its integrity verdict failed: flagged, ineligible: %s" % b["flags"])
        check(validate_run.validate(base) == [], "the record of a failed run is still a valid record")


def main():
    real = [a for a in sys.argv[1:4]] if len(sys.argv) >= 4 else None
    if len(os.sched_getaffinity(0)) < 3:
        print("SKIPPED: the runner's tests need at least 3 CPUs (a budget of 2 and one for the runner), this host has %d" % len(os.sched_getaffinity(0)))
        return 0
    if not (os.path.exists("/usr/bin/setpriv") or any(os.path.exists(p + "/setpriv") for p in os.environ.get("PATH", "").split(":"))):
        print("SKIPPED: setpriv (util-linux) is not installed")
        return 0
    with tempfile.TemporaryDirectory(prefix="bench_runner_test_") as tmp:
        for t in (test_order_layout_resume, test_refusals, test_smoke_readback, test_unrestricted, test_parallel_lane, test_parallel_overcommit, test_original_window, test_power, test_dirty, test_cleanup, test_spread):
            t(tmp)
        if real:
            test_real(tmp, *real)
            test_broken(tmp, real[0])
        else:
            print("NOTE: no programs given: the loopback smoke test with the real peers was not run")
    if failures:
        print("%d of %d checks failed" % (len(failures), checks[0]))
        return 1
    print("test_runner: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
