#!/usr/bin/env python3
"""test_validate.py: the deterministic part of the harness validation (tools/bench/validate), held without reading a clock or
the speed of the machine. The checks that do read them (a recovered cost, a rate, a rerun's agreement) are
`tools/bench/validate/validate.py` by name, with their output in the validation report.

  * the binomial bound a read-back loss is judged by: known values, and the exact tail it costs (a filter that is exactly right
    fails a check with probability below 1e-4 at every N the checks use);
  * the loss shim's drops are a function of the seed: the counts of seeds 1 to 5 at 1, 5 and 20 % over 100000 packets are
    pinned, and each is within the bound; the two directions use two seeds;
  * the netem read-back (written for the owner, root): the dry run lists the reviewed commands and changes nothing, the
    counters of a canned `tc -s qdisc` output parse, and the verdicts accept a loss that is configured and refuse one that is not;
  * the stub of known cost: the generated `tcp_framed` adds `--work-ns` to a responder only (and the ramp flags when asked), and
    keeps the pid (exec) so that the runner pins and the collectors watch the program itself;
  * the recovered-cost arithmetic on known numbers, including a harness that reads only one process's CPU (refused);
  * the observer: a process stopped after a known amount of work is read by the collectors and by the observer, independently,
    to the same tick, and its allowed CPUs are those it was pinned to;
  * core placement from /proc through the real runner and a stand-in peer: the processes are allowed exactly the CPU budget and
    only seen on it; a process that gives itself every CPU is reported by the observer and flagged `placement` by the runner;
  * the label of the host's state is the runner's reading of it (profile, adapter and governor), and a take starts from an empty folder;
  * every validation sweep file parses, and `validate.py` documents each of its checks.
"""
import contextlib
import io
import json
import os
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench", "validate"))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools", "collect"))
sys.path.insert(0, HERE)
import vlib as c  # noqa: E402
import netem_readback as nr  # noqa: E402
import procstat  # noqa: E402
import sweep as sw  # noqa: E402
import test_runner as tr  # noqa: E402
import udp_shim  # noqa: E402
import validate  # noqa: E402

failures = []
checks = [0]


def check(cond, what):
    checks[0] += 1
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


# ------------------------------------------------------------------------------------------------------------- statistics

def test_binomial():
    ok, frac, lo, hi = c.within_binomial(50, 1000, 0.05, 5)
    check(ok and frac == 0.05 and abs((hi - lo) / 2 - 5 * (0.05 * 0.95 / 1000) ** 0.5) < 1e-12, "50 of 1000 at 5 %% is the configured loss: %s" % ((ok, frac, lo, hi),))
    check(not c.within_binomial(100, 1000, 0.05, 5)[0], "10 % is not 5 % over 1000 packets")
    check(c.within_binomial(100, 1000, 0.05, 5)[0] is False and c.within_binomial(0, 0, 0.05, 5)[0] is False, "no packets, no verdict")
    # the exact tail of 5 standard deviations is small at every N the checks use (a normal tail is 5.7e-7; the binomial's is of the
    # same order for N this large)
    for n, p in ((17000, 0.01), (17000, 0.05), (17000, 0.2), (200000, 0.01), (2000, 0.2)):
        t = c.binomial_tail(n, p, 5)
        check(t < 1e-4, "a filter exactly at p=%g fails a 5 sd check over N=%d with probability %.2e" % (p, n, t))
    # known exact value: Binomial(4, 1/2) leaves 1 sd (= 1) of the mean (2) with probability 1 - P(X = 2) = 1 - 6/16
    check(abs(c.binomial_tail(4, 0.5, 0.5) - (1 - 6 / 16)) < 1e-12, "exact tail on a case worked by hand")
    # the bound shrinks as 1/sqrt(N)
    check(abs(c.binomial_bound(4000, 0.05, 5) * 2 - c.binomial_bound(1000, 0.05, 5)) < 1e-12, "the bound halves when N is four times larger")


PINNED = {(1, 0.01): 1012, (1, 0.05): 4938, (1, 0.2): 20071, (2, 0.01): 1011, (2, 0.05): 5012, (2, 0.2): 19891, (3, 0.01): 1078,
          (3, 0.05): 5011, (3, 0.2): 20132, (4, 0.01): 1023, (4, 0.05): 5010, (4, 0.2): 19933, (5, 0.01): 1026, (5, 0.05): 4922,
          (5, 0.2): 19811}


def test_shim_seeds():
    n = 100000
    for (seed, p), want in sorted(PINNED.items()):
        got = len(udp_shim.decide_drops(seed, p, n))
        check(got == want, "seed %d, p=%g, N=%d drops %d (pinned %d)" % (seed, p, n, got, want))
        check(c.within_binomial(got, n, p, validate.LOSS_Z)[0], "seed %d p=%g within 5 sd: %d" % (seed, p, got))
    check(udp_shim.decide_drops(1, 0.05, 1000) == udp_shim.decide_drops(1, 0.05, 1000), "the same seed drops the same packets")
    check(udp_shim.decide_drops(1, 0.05, 20000) != udp_shim.decide_drops(2, 0.05, 20000), "another seed another packets")
    # a prefix: the drops among the first 500 packets do not depend on how many follow (the count at any N is a function of the seed)
    check(udp_shim.decide_drops(3, 0.2, 500) == [i for i in udp_shim.decide_drops(3, 0.2, 5000) if i < 500], "drops are index-stable")
    # the shim's own two directions: seed and seed + 1
    sh = udp_shim.Shim(("127.0.0.1", 0), ("127.0.0.1", 9), 0.1, 0.1, seed=7)
    try:
        want = {"fwd": [sh.rng["fwd"].random() < 0.1 for _ in range(200)], "rev": [sh.rng["rev"].random() < 0.1 for _ in range(200)]}
    finally:
        sh.sock.close()
    check([i for i, d in enumerate(want["fwd"]) if d] == udp_shim.decide_drops(7, 0.1, 200), "the forward direction draws from the seed")
    check([i for i, d in enumerate(want["rev"]) if d] == udp_shim.decide_drops(8, 0.1, 200), "the reverse direction draws from seed + 1")


# ---------------------------------------------------------------------------------------------------------------- netem

TC_OUT = """qdisc netem 8001: root refcnt 2 limit 1000 loss 5%
 Sent 1230000 bytes 1000 pkt (dropped 52, overlimits 0 requeues 0)
 backlog 0b 0p requeues 0
"""
TC_OTHER = """qdisc fq_codel 0: root refcnt 2 limit 10240p flows 1024 quantum 1514 target 5ms interval 100ms memory_limit 32Mb ecn drop_batch 64
 Sent 5000 bytes 40 pkt (dropped 0, overlimits 0 requeues 0)
"""


def test_netem():
    check(nr.parse_qdisc(TC_OUT) == (1000, 52), "the counters of the root netem qdisc: %s" % (nr.parse_qdisc(TC_OUT),))
    check(nr.parse_qdisc(TC_OTHER) is None, "a root qdisc that is not netem has no counters to read back")
    check(nr.parse_qdisc(TC_OTHER + TC_OUT) == (1000, 52), "the netem line wins wherever it is")
    ok, n, k, frac, lo, hi = nr.qdisc_verdict((0, 0), (190000, 10000), 5.0)
    check(ok and n == 200000 and k == 10000 and frac == 0.05, "10000 of 200000 at 5 %% read back: %s" % ((ok, n, k, frac),))
    check(not nr.qdisc_verdict((100, 0), (190100, 10000), 6.0)[0], "5 % read back is not 6 % configured")
    check(nr.qdisc_verdict((1000, 52), (3000, 107), 5.0)[1] == 2000 + 55, "the verdict is of the counters' difference: N = sent + dropped since the first reading")
    check(nr.receiver_verdict(200000, 190000, 5.0)[0] and not nr.receiver_verdict(200000, 150000, 5.0)[0], "the receiver's count: 5 % lost is 5 %, 25 % is not")
    # the dry run: reviewed commands, nothing run, no root, nothing written
    before = set(os.listdir("/tmp"))
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "validate", "netem_readback.py"), "--dry-run"], capture_output=True, text=True,
                       cwd="/")
    check(p.returncode == 0, "the dry run exits 0 (no root needed): %s" % p.stderr[-200:])
    with open(os.path.join(HERE, "golden", "netem_readback_dry_run.txt")) as f:
        want = f.read()
    check(p.stdout == want, "the dry run lists the reviewed commands (tests/bench/golden/netem_readback_dry_run.txt)")
    check(set(os.listdir("/tmp")) == before or all(not x.startswith("netem_readback_") for x in set(os.listdir("/tmp")) - before), "the dry run creates nothing")
    lines = [ln for ln in p.stdout.splitlines() if ln.startswith("+ ")]
    allowed = ("tools/env/netns.sh check", "tools/env/netem.sh --on a --loss", "ip netns exec", "tools/env/netem.sh --on a down")
    check(all(any(ln[2:].startswith(a) for a in allowed) for ln in lines), "every command is a script of tools/env, a read in a namespace, or the load")
    check(sum("netem.sh --on a --loss" in ln and ln.endswith(" up") for ln in lines) == 3 and lines[-1] == "+ tools/env/netem.sh --on a down",
          "netem is brought up for 1, 5 and 20 % and taken down at the end")
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "validate", "netem_readback.py")], capture_output=True, text=True,
                       env=dict(os.environ))
    if os.geteuid() != 0:
        check(p.returncode == 2 and "needs root" in p.stderr, "without root and without --dry-run it refuses: rc %d" % p.returncode)


# ---------------------------------------------------------------------------------------------------------------- the stub

def test_stub(tmp):
    fake = os.path.join(tmp, "real")
    os.makedirs(fake)
    with open(os.path.join(fake, "tcp_framed"), "w") as f:
        f.write('#!/bin/sh\necho "pid=$$ $*"\n')
    os.chmod(os.path.join(fake, "tcp_framed"), 0o755)
    with open(os.path.join(fake, "udp_mmsg"), "w") as f:
        f.write("#!/bin/sh\n")
    os.chmod(os.path.join(fake, "udp_mmsg"), 0o755)
    d = c.stub_dir(os.path.join(tmp, "stub"), 25000, build_dir=fake)
    resp = subprocess.run([os.path.join(d, "tcp_framed"), "--hold", "--listen", "127.0.0.1:1"], capture_output=True, text=True).stdout.strip()
    req = subprocess.run([os.path.join(d, "tcp_framed"), "--hold", "--listen", "127.0.0.1:1", "--dest", "127.0.0.1:2"], capture_output=True, text=True).stdout.strip()
    check(resp.endswith("--listen 127.0.0.1:1 --work-ns 25000"), "the responder gets the work: %s" % resp)
    check(req.endswith("--dest 127.0.0.1:2") and "--work-ns" not in req, "the requester is started as it is: %s" % req)
    check(os.path.islink(os.path.join(d, "udp_mmsg")) and os.path.realpath(os.path.join(d, "udp_mmsg")) == os.path.realpath(os.path.join(fake, "udp_mmsg")),
          "udp_mmsg is the real one")
    d = c.stub_dir(os.path.join(tmp, "ramp"), 100000, 400000, 3)
    check("--work-ns 100000 --work-initial-ns 400000 --work-initial-for 3s" in open(os.path.join(d, "tcp_framed")).read(), "the ramp flags are in the wrapper")
    # exec: the program is the process the runner started (same pid): the shell does not stay in between
    pid_line = subprocess.run([os.path.join(c.stub_dir(os.path.join(tmp, "p"), 1, build_dir=fake), "tcp_framed"), "--x"], capture_output=True, text=True).stdout
    check(pid_line.startswith("pid="), "the wrapper runs the program: %s" % pid_line)
    real = subprocess.run(["sh", "-c", 'echo $$; exec "$0"', os.path.join(c.stub_dir(os.path.join(tmp, "q"), 1, build_dir=fake), "tcp_framed")], capture_output=True, text=True).stdout.split()
    check(len(real) >= 2 and real[0] == real[1][4:], "the wrapper execs the program, the pid does not change: %s" % real)


def test_recovered_cost():
    base = {"cpu": 20000, "rate": 50000}
    work = {"cpu": 120500, "rate": 1e9 / 119000}      # a stub that costs 100 us more per request, a responder-bound pipeline
    check(abs(c.recovered_cost(base, work, "cpu") - 100500) < 1e-6, "CPU: the added cost is the difference of the CPU per request")
    check(abs(c.recovered_cost(base, work, "rate") - 99000) < 1e-6, "rate: the added cost is the difference of 1 / rate")
    known = 100000
    check(abs(c.relative_error(c.recovered_cost(base, work, "cpu"), known)) <= 0.10, "recovered within 10 % of what was configured")
    # a harness that counts only one of the two processes' CPU does not recover it: the stub's work is in the responder, the
    # requester's CPU is what stays; counting only the requester would give about 0
    only_requester = {"cpu": 20000}, {"cpu": 20400}
    check(abs(c.relative_error(c.recovered_cost(*only_requester, "cpu"), known)) > 0.10, "a harness that read the wrong process is outside the bound")


# ------------------------------------------------------------------------------------------------------------ the observer

BUSY = """
import os, signal, time
t = time.process_time()
while time.process_time() - t < 0.35:
    pass
os.kill(os.getpid(), signal.SIGSTOP)
time.sleep(60)
"""


def stopped(pid, wait=20.0):
    end = time.monotonic() + wait
    while time.monotonic() < end:
        try:
            with open("/proc/%d/stat" % pid) as f:
                if f.read().rsplit(")", 1)[1].split()[0] == "T":
                    return True
        except OSError:
            return False
        time.sleep(0.02)
    return False


def test_observer(tmp):
    cpu = sorted(os.sched_getaffinity(0))[0]
    marker = os.path.join(tmp, "marker")
    proc = subprocess.Popen(["taskset", "-c", str(cpu), sys.executable, "-c", BUSY, "--json", os.path.join(marker, "run1", "req.json")])
    try:
        check(stopped(proc.pid), "the child burnt its CPU and stopped itself")
        w = c.Watch(marker)
        w.sample()
        w.sample()
        got = w.by_run()
        check(list(got) == [("run1", "req")], "the observer finds the process by its --json file: %s" % list(got))
        rec = got[("run1", "req")]
        by_collectors, why = procstat.read_process(proc.pid)
        independent = c.stat_fields(open("/proc/%d/stat" % proc.pid).read())
        ticks = independent["utime"] + independent["stime"]
        check(rec["ticks"] == ticks == round(by_collectors["cpu_s"] * c.TICK), "collectors and observer read the same CPU of a stopped process: %d, %d ticks" % (
            rec["ticks"], round(by_collectors["cpu_s"] * c.TICK)))
        check(rec["ticks"] >= round(0.30 * c.TICK), "the CPU is what the child burnt (at least 0.30 s of 0.35 s): %d ticks" % rec["ticks"])
        check(rec["allowed"] == {str(cpu)} and rec["cpus_seen"] <= {cpu}, "the observer reads the CPU the process was pinned to: %s, %s" % (rec["allowed"], rec["cpus_seen"]))
        check(rec["sched_ns"] / 1e9 >= 0.30 and abs(rec["sched_ns"] / 1e9 - ticks / c.TICK) <= 0.05 + 1.0 / c.TICK, "the scheduler's run time agrees with the ticks: %.3f s, %.2f s" % (rec["sched_ns"] / 1e9, ticks / c.TICK))
        check(c.placement_problems(str(cpu), 1, {"req": rec}) == [], "placement_problems: none for a process pinned as the budget says")
        check(any("allowed" in p for p in c.placement_problems("%d,%d" % (cpu, cpu + 1), 2, {"req": rec})), "placement_problems: a process not allowed the budget is reported")
        wide = dict(rec, allowed={"0-%d" % ((os.cpu_count() or 2) - 1)}, cpus_seen={cpu, (cpu + 1) % (os.cpu_count() or 1)})
        check(len(c.placement_problems(str(cpu), 1, {"req": wide})) >= 1, "placement_problems: a process allowed more is reported")
        check(any("runner" in p for p in c.placement_problems(str(cpu), 1, {"req": rec}, runner_allowed=[str(cpu)])), "placement_problems: a runner inside the budget is reported")
        pair = sorted(c.smt_siblings(cpu))
        if len(pair) >= 2:
            check(any("shares its core" in p for p in c.placement_problems("%d,%d" % tuple(pair[:2]), 2, {})), "placement_problems: hardware-thread siblings in a budget are reported")
        else:
            print("note: this host has no hardware-thread siblings: the sibling case was not exercised")
        check(any("sweep says" in p for p in c.placement_problems(str(cpu), 3, {})), "placement_problems: a budget of the wrong size is reported")
    finally:
        proc.send_signal(signal.SIGKILL)
        proc.wait()


# ----------------------------------------------------------------------------------------------------------- the runner

def test_placement_with_runner(tmp):
    lab = tr.fresh(tmp, "placement", extra_variants="")
    only = ["--only", "value=1", "--only", "repeat=1"]
    w = c.Watch(lab.runs, interval=0.01)
    w.start()
    try:
        r = lab.run(*only, FAKE_SECONDS="1.5")
    finally:
        w.stop()
    check(r.returncode == 0, "a run of the stand-in peer: exit %d %s" % (r.returncode, r.stdout[-300:]))
    d = lab.run_dirs()
    b = lab.doc(d[0], "bench.json")
    got = w.by_run()
    check(len(got) == 2, "the observer found the responder and the requester of the run: %s" % sorted(k[1] for k in got))
    problems = c.placement_problems(b["cpus"], b["cpu_budget"], {k[1]: v for k, v in got.items()})
    siblings = [p for p in problems if "shares its core" in p]
    others = [p for p in problems if p not in siblings]
    check(not others, "pinned by the runner: every process allowed exactly the budget %s, seen only on it: %s" % (b["cpus"], others))
    check(not [f for f in b["flags"] if f["flag"] == "placement"], "no placement flag for a process that stays where it was put")
    check({c.cpulist(v) == c.cpulist(b["cpus"]) for v in b["placement"].values()} == {True}, "bench.placement is the budget")
    # a process that gives itself every CPU
    lab2 = tr.fresh(tmp, "widen")
    w = c.Watch(lab2.runs, interval=0.01)
    w.start()
    try:
        r = lab2.run(*only, FAKE_SECONDS="1.5", FAKE_WIDEN="1")
    finally:
        w.stop()
    b = lab2.doc(lab2.run_dirs()[0], "bench.json")
    got = w.by_run()
    check(any(f["flag"] == "placement" for f in b["flags"]), "the runner flags a run whose process escaped its pinning: %s" % [f["flag"] for f in b["flags"]])
    problems = c.placement_problems(b["cpus"], b["cpu_budget"], {k[1]: v for k, v in got.items()})
    check(any("allowed" in p for p in problems) or (os.cpu_count() or 1) == len(c.cpulist(b["cpus"])), "the observer reports it too: %s" % problems[:2])


# ------------------------------------------------------------------------------------------------------- the files

def test_files():
    files = sorted(f for f in os.listdir(c.SWEEPS) if f.endswith(".toml"))
    check(len(files) == 5, "five validation sweeps: %s" % files)
    for f in files:
        try:
            s = sw.load(os.path.join(c.SWEEPS, f))
            check(s.name == f[:-5] and s.status == "ready", "%s parses and is ready" % f)
        except sw.SweepError as e:
            check(False, "%s: %s" % (f, e.errors))
    long, none = (sw.load(os.path.join(c.SWEEPS, "validate_warmup_%s.toml" % k)) for k in ("long", "none"))
    check(long.duration_s == none.duration_s == 8 and long.warmup_s == 4 and none.warmup_s == 0, "the warm-up sweeps differ in the warm-up only")
    check(set(validate.SWEEP.values()) == {os.path.join(c.SWEEPS, f) for f in files}, "validate.py names every validation sweep")
    doc = validate.__doc__
    check(all(name in doc for name in validate.CHECKS), "validate.py documents each of its checks: %s" % list(validate.CHECKS))
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "bench", "validate", "validate.py"), "--help"], capture_output=True, text=True)
    check(p.returncode == 0 and "calibrate" in p.stdout, "validate.py --help")
    # by-name checks are never in the gate: the gate runs this file, not validate.py
    gate = open(os.path.join(ROOT, "run_tests.sh")).read()
    check("tests/bench/test_validate.py" in gate and "validate/validate.py" not in gate, "the gate runs the structural test and not the timing checks")
    # kept_by_hand on known runs
    runs = [{"kind": "used", "bench": {"value": v}, "metrics": {"messages_per_s": m}} for v, m in ((0, 100.0), (0, 110.0), (5, 50.0), (5, 52.0), (20, 10.0))]
    kept = validate.kept_by_hand(runs)
    check(kept == {0.0: 100.0, 5.0: 100 * 51.0 / 105.0, 20.0: 100 * 10.0 / 105.0}, "throughput kept by hand: %s" % kept)


def test_power_label(tmp):
    """The label and the runner's reading of one state agree (F-028): the governor counts, as it does for the runner."""
    from lib import hostenv
    sysr = os.path.join(tmp, "sys-power")

    def put(rel, text):
        path = os.path.join(sysr, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text + "\n")
    old = os.environ.get("MDP_ENV_SYS")
    os.environ["MDP_ENV_SYS"] = sysr
    try:
        for ac, profile, governor, orientation in (("1", "performance", "performance", False), ("1", "performance", "powersave", True),
                                                   ("1", "balanced", "performance", True), ("0", "performance", "performance", True)):
            put("class/power_supply/AC/online", ac)
            put("class/power_supply/AC/type", "Mains")
            put("firmware/acpi/platform_profile", profile)
            put("devices/system/cpu/cpu0/cpufreq/scaling_governor", governor)
            got, label = c.power([0])
            runner = hostenv.power_state([0])["orientation_only"]
            check(got == runner == orientation, "ac=%s profile=%s governor=%s: orientation only %s, as the runner says (%s)" % (ac, profile, governor, orientation, runner))
            check(label.startswith("ORIENTATION ONLY") == orientation and (orientation is False or ("governor=" + governor) in label),
                  "the label says so and names the governor: %s" % label)
    finally:
        if old is None:
            os.environ.pop("MDP_ENV_SYS", None)
        else:
            os.environ["MDP_ENV_SYS"] = old
    # a take starts from an empty folder of its own; the folders of the other checks stay
    runs = os.path.join(tmp, "take")
    os.makedirs(os.path.join(runs, "calibrate", "w0", "old-run"))
    os.makedirs(os.path.join(runs, "loss"))
    validate.fresh_take(runs, "calibrate")
    check(not os.path.exists(os.path.join(runs, "calibrate")) and os.path.isdir(os.path.join(runs, "loss")), "a check starts without the runs of an earlier take")


def main():
    with tempfile.TemporaryDirectory(prefix="validate_test_") as tmp:
        test_binomial()
        test_shim_seeds()
        test_netem()
        test_stub(tmp)
        test_recovered_cost()
        test_observer(tmp)
        test_placement_with_runner(tmp)
        test_files()
        test_power_label(tmp)
    if failures:
        print("%d of %d checks failed" % (len(failures), checks[0]))
        return 1
    print("validation tests: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
