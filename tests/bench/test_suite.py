#!/usr/bin/env python3
"""test_suite.py: the benchmark suite's collection phase (tools/bench/suite.py, `./run_benchmarks.sh run`), held without measuring anything: no assertion
reads a clock or the speed of the machine.

  * the smoke profile, whole, on the fixtures: the committed manifest's items that have a `smoke` entry, through the real runner (tools/bench/run.py
    --smoke) with the stand-in peer of tests/bench/fake_peer.py as every program and fake environment scripts, a stand-in for the harness validation
    and for the profile jobs; the directory it leaves is accepted by `check`, every run in it is flagged `smoke_override` and not eligible, every file
    carries the label, a second `run --resume` does nothing, `report` over the directory writes its report under the label, `all` is the three phases in one directory
  * with a stand-in runner (tests/bench/fake_runner.py: the runner's own planning, run folders of the same names, no process) and the committed manifest:
    a suite killed (SIGKILL) halfway and resumed, one stopped with SIGTERM (exit 130, state saved) and resumed, a command ended by SIGINT (as Ctrl-C ends it: the item `interrupted`, exit 130, not retried, not `failed`; alone, to the group, in lanes), an item that fails (run twice, recorded, the suite goes on, retried by a resume), a flagged run set
    aside and taken again once (a neighbour, a change of the power state; not a dirty tree that was asked for), an item that stays flagged, an item that
    needs an environment the read-back does not confirm (not run, then taken once it is), an item a finding skips (and `--include-skipped`), the dirty
    tree, the manifest hash, the commit, the profile and the variants of a directory that is resumed, `--redo`, the variants filter, a group
  * the profile selection over synthetic runs (the point with the least headroom, a point a fixed job already profiles, a sweep without runs) and the
    auto job's execution; the profile items' takes
  * the real commands of the `build` item: each is a script that sets its own directory up, the counting build is made in a scratch directory twice
  * the validation checks off by default: `plan` and `run` leave the seven out with an explicit outcome that `check` and the report accept, `--with-validate` takes them (new directory, resume),
    an item named with `--item` runs without it, a group does not name its items, with `--jobs` the alone items drop out of the schedule
  * `--scale quick` (the sweeps with the runner's quick override, the profile jobs with their short windows, the validation checks as they are; the label, the name and the
    state file; the resume refusals; exclusive with the smoke profile; the plan's text)
  * `--jobs N` (items taken at the same time, each pinned to CPUs of its own): refused at the full scale and for fewer than one job; the lanes and the order by hand on a canned host and made-up
    items (disjoint cores, the core of CPU 0 left out, what runs alone, what waits for what); the state file whole while many threads record; with the stand-in runner, whose events are ordered
    by their writing (no clock): two items that must overlap wait for each other, the CPUs each saw are its lane's, the guard, a noise take after its reference take, a profile job after every sweep
    and an item that needs every core are ordered, a failed item does not stop the others, a neighbour flag is kept in a lane and sets a run aside for an item that runs alone, the smoke profile
    in parallel, the label, the name and the state file, the resume refusals, an interrupted parallel run resumed in the same lanes
  * `check` over a directory with data missing, an item the suite did not reach, and a directory that is none

Counts, names and exit statuses only.
"""
import contextlib
import io
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "bench"))
sys.path.insert(0, HERE)
import suite  # noqa: E402
import test_runner as tr  # noqa: E402
from lib import suite_budget, suite_manifest as sm, suite_schedule, suite_select as ss  # noqa: E402

SUITE_PY = os.path.join(ROOT, "tools", "bench", "suite.py")
FAKE_RUNNER, FAKE_VALIDATE, FAKE_PROFILE = (os.path.join(HERE, n) for n in ("fake_runner.py", "fake_validate.py", "fake_profile.py"))
failures = []
checks = [0]
# The runs of test_smoke are taken by the real runner, which reads the host's /proc/stat for the busy share of its CPUs: on a busy host (the gate's other steps) it flags the run
# `noisy_neighbour` and the suite sets it aside. The neighbour limit of 100 % takes the host's load out of what the test asserts (the flag itself is held with the stand-in runner).
NO_NEIGHBOUR = "--runner-arg=--noise-limit=1.0"


def check(cond, what):
    checks[0] += 1
    if not cond:
        failures.append(what)
        print("FAILED: " + what)


class Fix:
    """A temporary directory with fake environment scripts, a git repository, a fake /sys, a fake perf and a fake /proc for the suite to read."""

    def __init__(self, tmp, name):
        self.root = os.path.join(tmp, name)
        os.makedirs(self.root)
        self.lab = tr.fresh(self.root, "lab")
        self.bin = os.path.join(self.root, "bin")
        os.makedirs(self.bin)
        for exe in ("tcp_framed", "udp_mmsg"):
            os.symlink(tr.FAKE, os.path.join(self.bin, exe))
        self.out = os.path.join(self.root, "out")
        self.rlog = os.path.join(self.root, "runner.log")
        self.plog = os.path.join(self.root, "profile.log")
        self.path = os.path.join(self.root, "path")
        os.makedirs(self.path)
        with open(os.path.join(self.path, "perf"), "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(os.path.join(self.path, "perf"), 0o755)
        self.proc = os.path.join(self.root, "proc")
        os.makedirs(os.path.join(self.proc, "sys", "kernel"))
        with open(os.path.join(self.proc, "sys", "kernel", "perf_event_paranoid"), "w") as f:
            f.write("2\n")
        for name_ in ("stat", "loadavg"):
            shutil.copy("/proc/" + name_, os.path.join(self.proc, name_))
        open(self.rlog, "w").close()
        open(self.plog, "w").close()

    def env(self, fake_proc=True, **extra):
        e = self.lab.env_vars(FAKE_RUNNER_LOG=self.rlog, FAKE_PROFILE_LOG=self.plog, PATH=self.path + os.pathsep + os.environ["PATH"])
        if fake_proc:
            e["MDP_ENV_PROC"] = self.proc
        e.update(extra)
        return e

    def common(self, fake_runner=True, validate=True, no_build=True):
        a = ["--env-dir", self.lab.env, "--repo", self.lab.repo, "--out-root", self.out, "--noise-seconds", "0.01"] + (["--no-build"] if no_build else []) + [
             "--peer", tr.FAKE, "--bench-dir", self.bin, "--tool", "profile.py=" + FAKE_PROFILE]
        if validate:
            a += ["--tool", "validate.py=" + FAKE_VALIDATE]
        if fake_runner:
            a += ["--tool", "run.py=" + FAKE_RUNNER]
        return a

    def go(self, *args, env=None, fake_runner=True, **kw):
        """suite.main in this process with the fixture's environment; (exit status, stdout, stderr)."""
        env = env or self.env()
        old = dict(os.environ)
        os.environ.clear()
        os.environ.update(env)
        out, err = io.StringIO(), io.StringIO()
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                try:
                    rc = suite.main(list(args) + self.common(fake_runner, **kw))
                except SystemExit as e:
                    rc = e.code if isinstance(e.code, int) else 2
        finally:
            os.environ.clear()
            os.environ.update(old)
        return rc, out.getvalue(), err.getvalue()

    def go_report(self, data):
        old = dict(os.environ)
        out, err = io.StringIO(), io.StringIO()
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                rc = suite.main(["report", data])
        finally:
            os.environ.clear()
            os.environ.update(old)
        return rc, out.getvalue(), err.getvalue()

    def check_cmd(self, data, *more):
        old = dict(os.environ)
        out = io.StringIO()
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                rc = suite.main(["check", data] + list(more))
        finally:
            os.environ.clear()
            os.environ.update(old)
        return rc, out.getvalue()

    def data(self, n=-1):
        dirs = sorted(d for d in os.listdir(self.out) if d.startswith("suite-")) if os.path.isdir(self.out) else []
        return os.path.join(self.out, dirs[n]) if dirs else None

    def state(self, data=None):
        with open(os.path.join(data or self.data(), "suite.json")) as f:
            return json.load(f)

    def invocations(self):
        with open(self.rlog) as f:
            return [l.split() for l in f.read().splitlines()]


def items_arg(*ids):
    return ["--item", ",".join(ids)]


# ------------------------------------------------------------------------------------------------------------- the smoke profile

def test_smoke(tmp):
    fx = Fix(tmp, "smoke")
    if len(os.sched_getaffinity(0)) < 5:
        print("SKIPPED: the smoke profile's runs are pinned to 4 CPUs and the runner needs one more, this host has %d" % len(os.sched_getaffinity(0)))
        return
    rc, out, err = fx.go("run", "--profile", "smoke", "--runner-arg=--no-record", "--runner-arg=--noise-seconds", "--runner-arg=0.05", NO_NEIGHBOUR, fake_runner=False,
                         env=fx.env(fake_proc=False))
    check(rc == 0, "the smoke profile runs to the end on the fixtures (exit %d): %s" % (rc, (out + err)[-800:]))
    d = fx.data()
    check(d is not None and d.endswith("-smoke-1"), "the directory is named for the label, the commit and the smoke profile: %s" % d)
    st = fx.state(d)
    ran = sorted(k for k, v in st["items"].items() if v["outcome"] == sm.RAN)
    want = ["build", "drift-end", "drift-start", "env-capture", "msgsize_iops", "profile-reqresp_open1", "reqresp_loss", "reqresp_outstanding_mtu9000"]
    check(ran == want, "the items with a smoke entry ran, but the validation check that is off by default: %s" % ran)
    check(st["items"]["validate-placement"]["outcome"] == sm.NOT_RUN_OFF and st["items"]["validate-placement"]["text"] == "not run (off by default: --with-validate)",
          "the smoke profile's validation check is `not run (off by default)`: %s" % st["items"]["validate-placement"])
    check(all(v["outcome"] == sm.NOT_SELECTED for k, v in st["items"].items() if k not in want and k != "validate-placement"), "every other item is `not selected`")
    check(st["switches"] == [], "the directory records no switch")
    check(st["label"] == "SMOKE: not results", "the label of a smoke run says so: %s" % st["label"])
    check(st["profile"] == "smoke" and st["build"]["dirty"] is False, "the state file records the profile and the tree")
    rc2, text = fx.check_cmd(d)
    check(rc2 == 0 and text.rstrip().endswith("check: ok, exit 0"), "check accepts the directory: " + text[-300:])
    for item, n in (("msgsize_iops", 1), ("drift-start", 1), ("drift-end", 1), ("reqresp_outstanding_mtu9000", 1), ("reqresp_loss", 1)):
        check(st["items"][item]["runs"] == n, "%s took %d run" % (item, n))
    runs = [os.path.join(dp, f) for dp, _, fs in os.walk(os.path.join(d, "runs")) for f in fs if f == "bench.json"] + \
           [os.path.join(dp, f) for dp, _, fs in os.walk(os.path.join(d, "drift")) for f in fs if f == "bench.json"]
    check(len(runs) == 5, "five run folders (three sweeps, the two ends of the drift guard): %d" % len(runs))
    for p in runs:
        with open(p) as f:
            b = json.load(f)
        check(any(x["flag"] == "smoke_override" for x in b["flags"]) and b["eligible"] is False and b["quick"]["repeats"] == 1,
              "%s: flagged smoke_override, not eligible: %s" % (p, [x["flag"] for x in b["flags"]]))
    check(sorted(os.listdir(os.path.join(d, "env"))) == sorted(c["name"] + ".txt" for c in sm.load().item("env-capture")["capture"]), "one file per capture of the host")
    for name in ("power-state", "pinning"):
        with open(os.path.join(d, "env", name + ".txt")) as f:
            check(f.readline().strip() == "# label: SMOKE: not results", "the capture %s carries the label" % name)
    with open(os.path.join(d, "preflight.txt")) as f:
        check(f.readline().startswith("label: SMOKE: not results"), "preflight.txt carries the label")
    with open(fx.plog) as f:
        takes = f.read().splitlines()
    ready = st["preflight"]["state"]["ready"]["perf"]
    check((len(takes) == 3) == ready, "the profile job's three takes ran when perf was read as ready (%s): %d" % (ready, len(takes)))
    if takes:
        check(all(t.endswith("--smoke") for t in takes) and "--no-allocs" in takes[1] and ".r3" in takes[2], "the takes: the first full, the others short, all smoke: %s" % takes)
    for f in ("command.txt", "log.txt", "attempts.json"):
        check(os.path.exists(os.path.join(d, "items", "msgsize_iops", f)), "items/msgsize_iops/%s exists" % f)
    # a second run over the directory does nothing
    n_runs = len(fx.invocations())
    open(fx.plog, "w").close()
    rc3, out3, _ = fx.go("run", "--resume", d, fake_runner=False, env=fx.env(fake_proc=False))
    check(rc3 == 0 and " start (" not in out3 and open(fx.plog).read() == "", "a second run over a finished directory starts nothing (exit %d)" % rc3)
    # a resume with --with-validate takes the validation check that was off, and only it
    rcv, outv, errv = fx.go("run", "--resume", d, "--with-validate", fake_runner=False, env=fx.env(fake_proc=False))
    stv = fx.state(d)
    check(rcv == 0 and outv.count(" start (") == 1 and "validate-placement" in outv.split(" start (")[0].splitlines()[-1] and stv["items"]["validate-placement"]["outcome"] == sm.RAN
          and stv["switches"] == ["validate"], "a resume with --with-validate takes the validation check that was off and nothing else (exit %d): %s" % (rcv, (outv + errv)[-300:]))
    rcw, outw, _ = fx.go("run", "--resume", d, fake_runner=False, env=fx.env(fake_proc=False))
    check(rcw == 0 and " start (" not in outw and fx.state(d)["switches"] == ["validate"], "a resume without the flag keeps the switch and starts nothing (exit %d)" % rcw)
    check(fx.check_cmd(d)[0] == 0, "check accepts the directory with the validation taken")
    # --redo takes an item again: its runs go to aside/
    before = st["items"]["msgsize_iops"]["run_folders"]
    rc4, out4, _ = fx.go("run", "--resume", d, "--redo", "msgsize_iops", "--runner-arg=--no-record", NO_NEIGHBOUR, fake_runner=False, env=fx.env(fake_proc=False))
    check(rc4 == 0 and os.path.isdir(os.path.join(d, "aside", "msgsize_iops")) and len(os.listdir(os.path.join(d, "aside", "msgsize_iops"))) == 1,
          "--redo moves the item's run to aside/ and takes it again (exit %d)" % rc4)
    check(fx.state(d)["items"]["msgsize_iops"]["runs"] == 1 and len(before) == 1, "the item has its run again")
    with contextlib.redirect_stderr(io.StringIO()):
        check(suite.main(["report", "x"]) == 2 and suite.main(["compare", "a", "b"]) == 2, "report and compare of what is not a data directory or a result set: exit 2")
    # the report phase over the smoke directory: written, every file carries the label, nothing is eligible, and the report says it was no measurement
    rc5 = fx.go_report(d)
    check(rc5[0] == 0 and os.path.isfile(os.path.join(d, "report", "report.md")), "report over the smoke directory writes report.md (exit %d): %s" % (rc5[0], (rc5[1] + rc5[2])[-600:]))
    with open(os.path.join(d, "report", "report.md")) as f:
        first = f.read().split("\n", 6)
    check(any("SMOKE: not results" in l for l in first), "the report carries the label of the smoke run: %s" % first[:3])


# ---------------------------------------------------------------------------------------------------- a stand-in runner, the rest

SOME = ("msgsize_iops", "msgsize_bulk", "cores_iops", "reqresp_cores")


def test_kill_resume(tmp):
    fx = Fix(tmp, "kill")
    args = [sys.executable, SUITE_PY, "run"] + items_arg(*SOME) + fx.common()
    p = subprocess.run(args, env=fx.env(FAKE_KILL_AT="3"), capture_output=True, text=True, timeout=300)
    check(p.returncode == -signal.SIGKILL, "the suite was killed at the third item's runner (exit %d)" % p.returncode)
    d = fx.data()
    st = fx.state(d)
    check([st["items"][i]["outcome"] for i in SOME if i in st["items"]] == [sm.RAN, sm.RAN, "running"],
          "two items finished and the third was running: %s" % {i: st["items"].get(i, {}).get("outcome") for i in SOME})
    check(fx.check_cmd(d)[0] == 1, "check does not accept a directory that was killed")
    before = [x[0] for x in fx.invocations()]
    check(before == ["msgsize_iops", "msgsize_bulk"], "the runner ran the first two items before the kill: %s" % before)
    p = subprocess.run([sys.executable, SUITE_PY, "run", "--resume", d] + items_arg(*SOME) + fx.common(), env=fx.env(), capture_output=True, text=True, timeout=300)
    check(p.returncode == 0, "the resume finishes (exit %d): %s" % (p.returncode, (p.stdout + p.stderr)[-500:]))
    after = [x[0] for x in fx.invocations()]
    check(after == ["msgsize_iops", "msgsize_bulk", "cores_iops", "reqresp_cores"], "the finished items were not run again, the killed one was: %s" % after)
    check(p.stdout.count("ran before") == 2, "the resume says which items it skipped")
    rc, text = fx.check_cmd(d)
    check(rc == 0, "check accepts the finished directory: " + text[-300:])
    m = sm.load()
    check(fx.state(d)["items"]["cores_iops"]["runs"] == sm.run_count(m, m.item("cores_iops")), "the runs of an item are counted from its folders")


def test_all(tmp):
    """`all` is preflight, run and report in one new directory: with the stand-in runner (no run folders) the report says no sweep ran."""
    fx = Fix(tmp, "all")
    rc, out, err = fx.go("all", *items_arg(*SOME))
    d = fx.data()
    check(rc == 0 and d is not None and os.path.isfile(os.path.join(d, "report", "report.md")), "all ends with the report in the new directory (exit %d): %s" % (rc, (out + err)[-400:]))
    check(out.index("start (") < out.index("report: wrote") if "start (" in out else "report: wrote" in out, "the report comes after the run")
    rc2, text = fx.check_cmd(d)
    check(rc2 == 0, "check accepts the directory all left: " + text[-200:])


def test_interrupt(tmp):
    fx = Fix(tmp, "interrupt")
    p = subprocess.Popen([sys.executable, SUITE_PY, "run"] + items_arg(*SOME) + fx.common(), env=fx.env(FAKE_HANG_AT="2"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    for _ in range(600):  # a bound on the wait, not a verdict: the stand-in runner says when it is hanging
        if os.path.exists(fx.rlog + ".hung") or p.poll() is not None:
            break
        time.sleep(0.05)
    check(os.path.exists(fx.rlog + ".hung"), "the stand-in runner hangs at the second item")
    p.send_signal(signal.SIGTERM)
    out, _ = p.communicate(timeout=120)
    check(p.returncode == 130 and "run --resume" in out, "SIGTERM saves the state and exits 130 with the way on (exit %s): %s" % (p.returncode, out[-300:]))
    d = fx.data()
    st = fx.state(d)["items"]
    check(st["msgsize_iops"]["outcome"] == sm.RAN and st["msgsize_bulk"]["outcome"] == sm.INTERRUPTED, "the interrupted item is `interrupted`, the finished one `ran`: %s" % {k: v["outcome"] for k, v in st.items()})
    p = subprocess.run([sys.executable, SUITE_PY, "run", "--resume", d] + items_arg(*SOME) + fx.common(), env=fx.env(), capture_output=True, text=True, timeout=300)
    check(p.returncode == 0 and fx.check_cmd(d)[0] == 0, "the resume finishes it (exit %d)" % p.returncode)


def default_sigint():
    """For a child that must end by Ctrl-C: a process started from a job of a non-interactive shell inherits SIGINT ignored, and Python then never raises KeyboardInterrupt."""
    signal.signal(signal.SIGINT, signal.SIG_DFL)


def wait_for(path, p, bound=1200):
    """A bound on the wait, not a verdict: the stand-in check says when it is waiting (it writes the file `path()` names) or the suite has ended."""
    for _ in range(bound):
        if os.path.exists(path()) or p.poll() is not None:
            break
        time.sleep(0.05)
    return os.path.exists(path())


def test_interrupt_command(tmp):
    """A Ctrl-C reaches the commands of the items as well as the suite (the whole foreground group gets it) and ends them by the signal (exit status -2): the item is stopped
    (`interrupted`, exit 130, state saved, not retried, nothing started after it), never `failed`; `check` names it and `run --resume` takes it again. The stand-in validation
    check waits for the signal in its first invocation only."""
    pick = ("validate-placement", "validate-netem")
    # the signal reaches the command alone (the waiting thread of a lane sees nothing else first)
    fx = Fix(tmp, "int-command")
    p = subprocess.Popen([sys.executable, SUITE_PY, "run"] + items_arg(*pick) + fx.common(), env=fx.env(FAKE_VALIDATE_HANG="placement"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         preexec_fn=default_sigint)
    pidfile = lambda: os.path.join(fx.data() or "", "validate", "hung.pid")
    check(wait_for(pidfile, p), "the stand-in check waits")
    with open(pidfile()) as f:
        os.kill(int(f.read()), signal.SIGINT)
    out, _ = p.communicate(timeout=120)
    d = fx.data()
    st = fx.state(d)["items"]
    check(p.returncode == 130 and "run --resume" in out, "a command ended by SIGINT stops the suite: exit 130 with the way on (exit %s): %s" % (p.returncode, out[-300:]))
    check(st["validate-placement"]["outcome"] == sm.INTERRUPTED and "validate-netem" not in st, "the item is `interrupted`, the next one not taken: %s" % {k: v["outcome"] for k, v in st.items()})
    check(not os.path.exists(os.path.join(d, "items", "validate-placement", "attempts.json")), "no attempt is recorded for it (it was not run again)")
    with open(os.path.join(d, "items", "validate-placement", "log.txt")) as f:
        log = f.read()
    check(log.count("$ ") == 1 and "exit -2" in log and log.rstrip().endswith("(interrupted)"), "the log shows one command, its end by the signal and the interruption: %s" % log[-200:])
    rc, text = fx.check_cmd(d)
    check(rc == 1 and "GAP validate-placement: interrupted" in text and "failed" not in text.lower().replace("failed once", ""), "check names the interrupted item and does not call it failed: " + text[-400:])
    p2 = subprocess.run([sys.executable, SUITE_PY, "run", "--resume", d] + items_arg(*pick) + fx.common(), env=fx.env(FAKE_VALIDATE_HANG="placement"), capture_output=True, text=True, timeout=300)
    st2 = fx.state(d)["items"]
    check(p2.returncode == 0 and st2["validate-placement"]["outcome"] == sm.RAN and st2["validate-netem"]["outcome"] == sm.RAN and fx.check_cmd(d)[0] == 0,
          "a resume takes the interrupted item again and the rest (exit %d): %s" % (p2.returncode, (p2.stdout + p2.stderr)[-300:]))
    # the signal reaches the whole group, as Ctrl-C does: the suite and the command
    fx = Fix(tmp, "int-group")
    p = subprocess.Popen([sys.executable, SUITE_PY, "run"] + items_arg(*pick) + fx.common(), env=fx.env(FAKE_VALIDATE_HANG="placement"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         start_new_session=True, preexec_fn=default_sigint)
    pidfile = lambda: os.path.join(fx.data() or "", "validate", "hung.pid")
    check(wait_for(pidfile, p), "the stand-in check waits (group)")
    os.killpg(p.pid, signal.SIGINT)
    out, _ = p.communicate(timeout=120)
    st = fx.state()["items"]
    check(p.returncode == 130 and st["validate-placement"]["outcome"] == sm.INTERRUPTED and "validate-netem" not in st,
          "SIGINT to the group: exit 130, the item `interrupted` (exit %s): %s" % (p.returncode, {k: v["outcome"] for k, v in st.items()}))
    # in lanes the waiting thread is not the main thread, and the group's signal reaches the commands of the items running beside it
    if len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the interrupt in lanes): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        return
    fx = Fix(tmp, "int-lanes")
    p = subprocess.Popen([sys.executable, SUITE_PY, "run", "--scale", "quick", "--jobs", "2"] + items_arg("validate-placement", "msgsize_iops") + fx.common(),
                         env=fx.env(FAKE_VALIDATE_HANG="placement"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True, preexec_fn=default_sigint)
    pidfile = lambda: os.path.join(fx.data() or "", "validate", "hung.pid")
    check(wait_for(pidfile, p), "the stand-in check waits (lanes)")
    os.killpg(p.pid, signal.SIGINT)
    out, _ = p.communicate(timeout=120)
    st = fx.state()["items"]
    check(p.returncode == 130 and st["validate-placement"]["outcome"] == sm.INTERRUPTED and "msgsize_iops" not in st,
          "SIGINT to the group of a parallel run: exit 130, the item `interrupted`, nothing after it taken (exit %s): %s" % (p.returncode, {k: v["outcome"] for k, v in st.items()}))


def plan_rows(out):
    return {l.split()[1]: l for l in out.splitlines() if l.split() and l.split()[0].isdigit()}


def test_validate_switch(tmp):
    """The validation checks are off by default: `plan` and `run` leave the seven out with an explicit outcome `check` and the report accept; `--with-validate` takes them (in a new
    directory and in a resume); an item named with `--item` runs without it, a `--group` does not name its items; with the checks off the items that run alone drop out of the
    schedule of `--jobs`."""
    m = sm.load()
    names = [i["id"] for i in m.items if i["kind"] == "validate"]
    off = "not run (off by default: --with-validate)"
    check(len(names) == 7 and all(m.item(n).get("switch") == "validate" for n in names), "the seven validation items carry the switch in the manifest: %s" % names)
    fx = Fix(tmp, "vsw")
    rc, out, err = fx.go("plan", "--group", "env")
    rows = plan_rows(out)
    check(rc == 0 and all(off in rows[n] for n in names) and "7 not run (off by default)" in out and "6 to run" in out, "plan leaves the seven out with the outcome (exit %d): %s" % (rc, out[-600:]))
    check("--with-validate takes them" in out, "plan says what takes them")
    rc, out, _ = fx.go("plan", "--group", "env", "--with-validate")
    rows = plan_rows(out)
    check(rc == 0 and all(off not in rows[n] and rows[n].split()[4] == "run" for n in names) and "13 to run" in out and "0 not run (off by default)" in out, "plan --with-validate takes them")
    rc, out, _ = fx.go("plan", "--item", "validate-loss,msgsize_iops")
    rows = plan_rows(out)
    check(rc == 0 and off not in out and rows["validate-loss"].split()[4] == "run", "plan --item names a check: it runs without the switch")
    rc, out, _ = fx.go("plan", "--profile", "smoke")
    check(rc == 0 and off in plan_rows(out)["validate-placement"], "the smoke profile's check is off too")
    rc, out, _ = fx.go("plan", "--profile", "smoke", "--with-validate")
    check(rc == 0 and plan_rows(out)["validate-placement"].split()[4] == "run" and "validate-netem" in plan_rows(out) and "not selected (smoke)" in plan_rows(out)["validate-netem"],
          "--with-validate in the smoke profile takes the one check that has a smoke entry")
    # --jobs: the checks that are off are not in the schedule (they run alone: every one would hold the others back)
    rc, out, err = fx.go("plan", "--group", "env", "--scale", "quick", "--jobs", "2")
    if rc == 0:
        rc2, out2, _ = fx.go("plan", "--group", "env", "--scale", "quick", "--jobs", "2", "--with-validate")
        n_off = re.search(r"(\d+) items run alone", out), re.search(r"(\d+) items run alone", out2)
        check(rc2 == 0 and n_off[0] and n_off[1] and int(n_off[1].group(1)) - int(n_off[0].group(1)) == 7, "with the checks off seven alone items drop out of the schedule: %s" % [x and x.group(0) for x in n_off])
    else:
        print("SKIPPED (the schedule of the checks): --jobs 2 is refused on this host: %s" % err.strip()[:100])
    pool, reserved = suite_schedule_example()
    t_off = sm.format_plan(m, sm.EXAMPLE_STATE, groups=["env"], scale="quick", jobs=4, pool=pool, reserved=reserved)
    t_on = sm.format_plan(m, sm.EXAMPLE_STATE, groups=["env"], scale="quick", jobs=4, pool=pool, reserved=reserved, switches=("validate",))
    check("4 items run alone" in t_off and "11 items run alone" in t_on and "2 in a lane" in t_off and "2 in a lane" in t_on, "on the canned host: 4 items alone with the checks off, 11 with them, two in lanes either way")
    # run: a group does not name its items; the outcome is recorded, check and the report accept it, a resume with the switch takes them
    rc, out, err = fx.go("run", "--group", "env")
    d = fx.data()
    st = fx.state(d)["items"]
    check(rc == 0 and all(st[n]["outcome"] == sm.NOT_RUN_OFF and st[n]["text"] == off for n in names), "run --group env records the seven as off (exit %d): %s" % (rc, {n: st[n]["outcome"] for n in names}))
    check(all("%s %s" % (n, off) in re.sub(r" +", " ", out) for n in names), "the run says so, once per item")
    check(not os.path.exists(os.path.join(d, "validate")), "no check was started")
    check(fx.state(d)["switches"] == [], "no switch is recorded")
    rc2, text = fx.check_cmd(d)
    check(rc2 == 0 and text.count(off) == 7 and "7 not run (off by default)" in text and "run --resume %s --with-validate" % d in text and text.rstrip().endswith("check: ok, exit 0"),
          "check accepts the directory, lists the seven and says how they are taken (exit %d): %s" % (rc2, text[-500:]))
    rc3, text3 = fx.check_cmd(d, "--complete")
    check(rc3 == 1 and "INCOMPLETE validate-loss" in text3, "check --complete wants them (exit %d)" % rc3)
    rc4, out4, err4 = fx.go_report(d)
    check(rc4 == 0 and "check of the data directory: ok" in out4 and "not taken" in open(os.path.join(d, "report", "sections", "state.md")).read(), "the report is written, its check ok, and the state section says the validation was not taken (exit %d): %s" % (rc4, (out4 + err4)[-300:]))
    rc5, out5, err5 = fx.go("run", "--resume", d, "--group", "env", "--with-validate")
    st = fx.state(d)
    check(rc5 == 0 and all(st["items"][n]["outcome"] == sm.RAN for n in names) and st["switches"] == ["validate"] and fx.check_cmd(d)[0] == 0 and fx.check_cmd(d, "--complete")[0] == 0,
          "a resume with --with-validate takes the seven and `check --complete` is satisfied (exit %d): %s" % (rc5, (out5 + err5)[-300:]))
    # run --with-validate in a new directory; and an item named runs without it
    fx2 = Fix(tmp, "vsw2")
    rc, out, _ = fx2.go("run", "--item", "validate-loss,validate-noise,msgsize_iops")
    st = fx2.state()["items"]
    check(rc == 0 and st["validate-loss"]["outcome"] == sm.RAN and st["validate-noise"]["outcome"] == sm.RAN and st["msgsize_iops"]["outcome"] == sm.RAN, "--item takes the checks it names without the switch (exit %d)" % rc)
    check(fx2.state()["switches"] == [], "a named item records no switch")
    fx3 = Fix(tmp, "vsw3")
    rc, out, _ = fx3.go("run", "--group", "env", "--with-validate")
    st = fx3.state()
    check(rc == 0 and all(st["items"][n]["outcome"] == sm.RAN for n in names) and st["switches"] == ["validate"], "run --with-validate takes the seven and records the switch (exit %d)" % rc)
    # a directory of the older manifest is refused for a resume
    doc = fx3.state()
    doc["manifest_hash"] = "0" * 64
    with open(os.path.join(fx3.data(), "suite.json"), "w") as f:
        json.dump(doc, f)
    rc, out, err = fx3.go("run", "--resume", fx3.data())
    check(rc == 2 and "manifest" in err, "a directory taken with another manifest is refused for a resume (exit %d)" % rc)


def suite_schedule_example():
    from lib import suite_schedule
    return suite_schedule.example_cores()


def test_failure(tmp):
    fx = Fix(tmp, "fail")
    rc, out, err = fx.go("run", *items_arg(*SOME), env=fx.env(FAKE_FAIL="cores_iops"))
    check(rc == 1, "an item that fails makes the suite exit 1 (exit %d)" % rc)
    st = fx.state()["items"]
    check(st["cores_iops"]["outcome"] == sm.FAILED and st["cores_iops"]["attempts"] == 2 and st["cores_iops"]["exit"] == 1, "the failed item is recorded with its two attempts: %s" % st["cores_iops"])
    check([x[0] for x in fx.invocations()].count("cores_iops") == 2, "the item was run once more")
    check(st["reqresp_cores"]["outcome"] == sm.RAN and st["msgsize_bulk"]["outcome"] == sm.RAN, "the suite went on after the failed item")
    check("FAILED cores_iops" in out and "check: FAIL" in out, "the end of the run lists the failed item")
    rc2, text = fx.check_cmd(fx.data())
    check(rc2 == 1 and "FAILED cores_iops" in text, "check fails on it")
    rc3, out3, _ = fx.go("run", "--resume", fx.data(), *items_arg(*SOME))
    check(rc3 == 0 and fx.state()["items"]["cores_iops"]["outcome"] == sm.RAN, "a resume retries the failed item and finishes (exit %d)" % rc3)
    # the harness validation failing is a failed item too
    fx2 = Fix(tmp, "failvalidate")
    rc, out, _ = fx2.go("run", *items_arg("validate-placement", "msgsize_iops"), env=fx2.env(FAKE_VALIDATE_EXIT="1"))
    check(rc == 1 and fx2.state()["items"]["validate-placement"]["outcome"] == sm.FAILED and fx2.state()["items"]["msgsize_iops"]["outcome"] == sm.RAN,
          "a validation that fails is a failed item and the suite goes on (exit %d)" % rc)


def test_flagged(tmp):
    fx = Fix(tmp, "flag")
    rc, out, _ = fx.go("run", *items_arg("msgsize_iops"), env=fx.env(FAKE_FLAG_ONCE="msgsize_iops"))
    st = fx.state()["items"]["msgsize_iops"]
    check(rc == 0 and st["outcome"] == sm.RAN and len(st["aside"]) == 1 and st["aside"][0]["flags"] == ["noisy_neighbour"], "a run flagged noisy_neighbour is set aside: %s" % st.get("aside"))
    d = fx.data()
    check(os.path.isdir(os.path.join(d, st["aside"][0]["to"])), "the set-aside run is in aside/")
    names = [x for x in os.listdir(os.path.join(d, "runs", "msgsize_iops"))]
    check(len(names) == st["runs"] and st["aside"][0]["run"] in names, "the flagged run was taken again under the same name (it is the same run): %d folders" % len(names))
    check([x[0] for x in fx.invocations()] == ["msgsize_iops", "msgsize_iops"] and "flagged" not in st, "two invocations, nothing flagged after the retake")
    check(fx.check_cmd(d)[0] == 0, "check accepts it")
    # flagged again after the retake: once only; the run stays and is recorded
    fx = Fix(tmp, "flag2")
    rc, _, _ = fx.go("run", *items_arg("msgsize_iops"), env=fx.env(FAKE_FLAG_ALWAYS="msgsize_iops"))
    st = fx.state()["items"]["msgsize_iops"]
    check(rc == 0 and len(st["aside"]) == 1 and len(st["flagged"]) == 1 and [x[0] for x in fx.invocations()] == ["msgsize_iops"] * 2, "a run flagged again is retaken once, then recorded: %s" % st.get("flagged"))
    # a change of the power state while the item ran
    fx = Fix(tmp, "flag3")
    rc, _, _ = fx.go("run", *items_arg("msgsize_iops"), env=fx.env(FAKE_POWER_CHANGE="msgsize_iops"))
    st = fx.state()["items"]["msgsize_iops"]
    check(len(st["aside"]) == 1 and st["aside"][0]["flags"] == ["power_state_changed"], "a run whose power state is not the one read at the start is set aside: %s" % st.get("aside"))
    # a dirty tree that was asked for is not a reason to retake
    fx = Fix(tmp, "flag4")
    fx.lab.make_repo(dirty=True)
    rc, out, err = fx.go("run", *items_arg("msgsize_iops"), env=fx.env(FAKE_FLAG_ONCE="msgsize_iops", FAKE_FLAG="dirty_tree"))
    check(rc == 2 and "dirty" in err and fx.data() is None, "a dirty tree is refused at the start (exit %d): %s" % (rc, err[-200:]))
    rc, out, err = fx.go("run", "--allow-dirty", *items_arg("msgsize_iops"), env=fx.env(FAKE_FLAG_ONCE="msgsize_iops", FAKE_FLAG="dirty_tree"))
    st = fx.state()
    check(rc == 0 and st["items"]["msgsize_iops"]["aside"] == [] and st["build"]["dirty"] is True and fx.data().endswith("-dirty-1"),
          "--allow-dirty runs, names the directory, and does not retake for the dirty_tree flag it asked for (exit %d)" % rc)


def test_not_run(tmp):
    fx = Fix(tmp, "notrun")
    ids = ("reqresp_rtt", "loss_wide_shim-raw-udp", "msgsize_iops")
    rc, out, _ = fx.go("run", *items_arg(*ids), env=fx.env(FAKE_REFUSE="reqresp_rtt"))
    st = fx.state()["items"]
    check(rc == 0, "items not run are outcomes: exit 0 (exit %d)" % rc)
    check(st["reqresp_rtt"]["outcome"] == sm.NOT_RUN_ENV and st["reqresp_rtt"]["text"] == "not run (environment not confirmed: netns-1500)", "an item whose need the read-back does not confirm is not run: %s" % st["reqresp_rtt"])
    check(st["loss_wide_shim-raw-udp"]["text"].startswith("not run (finding "), "an item a finding skips is not run: %s" % st["loss_wide_shim-raw-udp"])
    check(st["msgsize_iops"]["outcome"] == sm.RAN and [x[0] for x in fx.invocations()] == ["msgsize_iops"], "the runner was started for no item that was not run")
    d = fx.data()
    rc1, text = fx.check_cmd(d)
    check(rc1 == 0 and "python3 tools/bench/run.py reqresp_rtt" in text, "check accepts them and prints the command that takes them: " + text[-400:])
    rc2, text = fx.check_cmd(d, "--complete")
    check(rc2 == 1 and "INCOMPLETE reqresp_rtt" in text, "check --complete fails on them")
    check("netns.sh --mtu 1500 up" in open(os.path.join(d, "preflight.txt")).read(), "the root command is printed (and never run)")
    # the owner did the cycle: the resume takes it
    rc3, out3, _ = fx.go("run", "--resume", d, *items_arg(*ids))
    st = fx.state()["items"]
    check(rc3 == 0 and st["reqresp_rtt"]["outcome"] == sm.RAN and st["loss_wide_shim-raw-udp"]["outcome"] == sm.NOT_RUN_FINDING, "a resume takes the item once the read-back confirms its need (exit %d)" % rc3)
    check([x[0] for x in fx.invocations()] == ["msgsize_iops", "reqresp_rtt"], "and nothing that ran before: %s" % [x[0] for x in fx.invocations()])
    rc4, out4, _ = fx.go("run", "--resume", d, "--include-skipped", "loss_wide_shim-raw-udp", *items_arg(*ids))
    check(rc4 == 0 and fx.state()["items"]["loss_wide_shim-raw-udp"]["outcome"] == sm.RAN, "--include-skipped attempts an item a finding skips (exit %d)" % rc4)
    check(fx.check_cmd(d, "--complete")[0] == 0, "nothing is left that is not run")


def test_refusals(tmp):
    fx = Fix(tmp, "refuse")
    check(fx.go("run", "--redo", "msgsize_iops")[0] == 2, "--redo without --resume is refused")
    check(fx.go("run", "--resume", os.path.join(fx.root, "nowhere"))[0] == 2, "a directory that is none cannot be resumed")
    rc, out, _ = fx.go("run", *items_arg("msgsize_iops"))
    d = fx.data()
    with open(sm.MANIFEST) as f:
        text = f.read()
    other = os.path.join(fx.root, "other.toml")
    with open(other, "w") as f:
        f.write(text.replace('retries = 1', 'retries = 2', 1))
    rc, out, err = fx.go("run", "--resume", d, "--manifest", other)
    check(rc == 2 and "manifest" in err and "refused to resume" in err, "a resume with another manifest is refused (exit %d): %s" % (rc, err[-200:]))
    rc, out, err = fx.go("run", "--resume", d, "--profile", "smoke")
    check(rc == 2 and "profile" in err, "a resume under another profile is refused: " + err[-200:])
    rc, out, err = fx.go("run", "--resume", d, "--variants", "tcp_framed")
    check(rc == 2 and "variants" in err, "a resume with other variants is refused: " + err[-200:])
    git = ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-C", fx.lab.repo]
    with open(os.path.join(fx.lab.repo, "a.txt"), "w") as f:
        f.write("three\n")
    subprocess.run(git + ["commit", "-q", "-a", "-m", "three"], check=True)
    rc, out, err = fx.go("run", "--resume", d)
    check(rc == 2 and "tree" in err, "a resume at another commit is refused: " + err[-200:])
    rc, text = fx.check_cmd(d, "--manifest", other)
    check(rc == 1 and "MANIFEST" in text, "check names a manifest that is not the one the data was taken with")
    check(fx.check_cmd(os.path.join(fx.root, "nowhere"))[0] == 2, "check of a directory that is none: exit 2")
    rc, out, err = fx.go("run", *items_arg("no-such-item"))
    check(rc == 0 and "not selected (selection)" in out, "an item name that matches nothing leaves every item `not selected`")


def test_selection(tmp):
    fx = Fix(tmp, "select")
    rc, out, _ = fx.go("run", "--group", "env", "--item", "validate-placement,drift-start,msgsize_iops", "--variants", "tcp_framed")
    st = fx.state()["items"]
    check(rc == 0 and st["validate-placement"]["outcome"] == sm.RAN and st["drift-start"]["outcome"] == sm.RAN, "the group and the item filters select (exit %d)" % rc)
    check(st["msgsize_iops"]["text"] == "not selected (selection)", "an item outside the group is not selected: %s" % st["msgsize_iops"])
    names = os.listdir(os.path.join(fx.data(), "drift", "start", "msgsize_iops"))
    check(len(names) == 6 and all(n.startswith("tcp_framed.") for n in names), "--variants restricts the runs to those variants: %s" % names[:3])
    rc, out, _ = fx.go("run", "--variants", "tcp_framed", *items_arg("msgsize_iops", "pattern_oneway"))
    st = fx.state()["items"]
    check(st["pattern_oneway"]["text"] == "not selected (variants)" and st["msgsize_iops"]["outcome"] == sm.RAN, "an item with no run of the variants is `not selected (variants)`: %s" % st["pattern_oneway"])
    check(all(n.startswith("tcp_framed.") for n in os.listdir(os.path.join(fx.data(), "runs", "msgsize_iops"))), "the library's rows are not taken under --variants tcp_framed")
    rc, out, _ = fx.go("plan", "--group", "mdp-loss", env=fx.env(FAKE_REFUSE="reqresp_rtt,reqresp_loss_netns,loss_wide_netns"))
    check(rc == 0 and "11 items: 7 to run" in out, "plan runs on the fixtures' state: " + out[-200:])
    rc, out, _ = fx.go("preflight")
    check(rc == 0 and "label of every number of this run: results" in out and "programs: perf found" in out, "preflight prints the label and the programs")


# --------------------------------------------------------------------------------------------------------- profile jobs

def synthetic_runs(root, busy):
    """Copies of the report fixture's runs of the library with the thread utilizations of `busy` ({outstanding: share of the busiest thread})."""
    src = os.path.join(ROOT, "tests", "bench", "fixtures", "runs", "reqresp_outstanding_mtu9000")
    dst = os.path.join(root, "reqresp_outstanding_mtu9000")
    os.makedirs(dst)
    for r in sorted(os.listdir(src)):
        if not r.startswith("unoptimized.") or not os.path.exists(os.path.join(src, r, "run.json")):
            continue
        shutil.copytree(os.path.join(src, r), os.path.join(dst, r))
        p = os.path.join(dst, r, "run.json")
        with open(p) as f:
            d = json.load(f)
        v = int(d["bench"]["value"])
        for peer in d["peers"]:
            peer["collectors"] = {"available": True, "process": {"available": True, "observed_s": 10.0, "cpu_s": 5.0,
                                                                  "threads": [{"name": "mdp-recv", "cpu_s": 10 * busy.get(v, 0.3)}, {"name": "mdp-send", "cpu_s": 2.0}]}}
        with open(p, "w") as f:
            json.dump(d, f)


def test_selection_rule(tmp):
    runs = os.path.join(tmp, "synthetic", "runs")
    synthetic_runs(runs, {16: 0.9, 1: 0.5})
    rule = {"sweeps": ["reqresp_outstanding_mtu9000", "msgsize_iops"]}
    items, notes = ss.select(runs, rule, sm.profile_configs())
    check([i["id"] for i in items] == ["profile-auto-reqresp_outstanding_mtu9000-16"] and items[0]["takes"] == 1 and items[0]["config"]["value"] == "16",
          "the point with the least headroom (16 open, busiest thread 0.9) gets an auto job: %s" % [i["id"] for i in items])
    check(any("msgsize_iops: no runs" in n for n in notes), "a sweep without runs is named and leaves the list alone: %s" % notes)
    check('[auto-reqresp_outstanding_mtu9000-16]' in ss.configs_toml(items) and 'value = "16"' in ss.configs_toml(items), "the configurations file of the job")
    runs2 = os.path.join(tmp, "synthetic2", "runs")
    synthetic_runs(runs2, {1: 0.95, 16: 0.5})
    items, notes = ss.select(runs2, rule, sm.profile_configs())
    check(items == [] and any("fixed job reqresp_open1" in n for n in notes), "a point a fixed job already profiles gets no auto job: %s" % notes)


def test_profile_items(tmp):
    fx = Fix(tmp, "profiles")
    runs = os.path.join(tmp, "synth3", "runs")
    synthetic_runs(runs, {16: 0.9})
    # the auto job runs from the data of the directory: its runs are put where the suite reads them before the profile group starts
    orig = ss.select

    def select_over_synthetic(runs_dir, rule, configs, variant="unoptimized"):
        return orig(runs, rule, configs, variant)
    ss.select = select_over_synthetic
    try:
        rc, out, err = fx.go("run", "--group", "profile")
    finally:
        ss.select = orig
    st = fx.state()
    check(rc == 0, "the profile group runs (exit %d): %s" % (rc, (out + err)[-400:]))
    check(st["auto_items"] and st["auto_items"][0]["job"] == "auto-reqresp_outstanding_mtu9000-16", "the data selected an auto job: %s" % st["auto_items"])
    check(st["items"]["profile-auto-reqresp_outstanding_mtu9000-16"]["outcome"] == sm.RAN, "the auto job ran")
    check("profile selection" in out and "the least headroom is at 16" in out, "the selection is said")
    d = fx.data()
    check(os.path.exists(os.path.join(d, "profiles", "auto.toml")), "profiles/auto.toml is the auto job's configurations file")
    with open(fx.plog) as f:
        lines = f.read().splitlines()
    auto = [l for l in lines if "auto-reqresp" in l]
    check(len(auto) == 1 and "--configs" in auto[0] and "--smoke" not in auto[0], "the auto job is one take with its configurations file: %s" % auto)
    three = [l for l in lines if l.startswith("run oneway_cores4 ")]
    check(len(three) == 3 and "--no-allocs" not in three[0] and all("--no-allocs" in x for x in three[1:]) and three[2].split("--out ")[1].split()[0].endswith("profiles/oneway_cores4.r3"),
          "a probed job has its full take and two short ones in .r2 and .r3: %s" % three)
    singles = [l for l in lines if l.startswith("run oneway_overload ") and "oneway_overload.cpus8" in l]
    check(len(singles) == 1 and "--cpus" in singles[0], "the job with its own CPU list passes it: %s" % singles)
    rc2, text = fx.check_cmd(d, "--group", "profile")
    check(rc2 == 0, "check accepts the directory with the auto job: " + text[-300:])
    check(fx.state()["items"]["msgsize_iops"]["text"] == "not selected (selection)", "the items outside the group are recorded `not selected`")
    shutil.rmtree(os.path.join(d, "profiles", "oneway_cores4.r2"))
    rc2, text = fx.check_cmd(d, "--group", "profile")
    check(rc2 == 1 and "DATA profile-oneway_cores4: ran, but profiles/oneway_cores4.r2 is missing" in text, "a missing take is found by check")
    # perf not usable: the profile items are not run (environment)
    fx2 = Fix(tmp, "noperf")
    with open(os.path.join(fx2.proc, "sys", "kernel", "perf_event_paranoid"), "w") as f:
        f.write("3\n")
    rc, out, _ = fx2.go("run", *items_arg("profile-reqresp_open64"))
    check(rc == 0 and fx2.state()["items"]["profile-reqresp_open64"]["outcome"] == sm.NOT_RUN_ENV and open(fx2.plog).read() == "",
          "perf that cannot be used leaves the profile items `not run (environment not confirmed: perf)`")
    # a failing job
    fx3 = Fix(tmp, "profilefail")
    rc, out, _ = fx3.go("run", *items_arg("profile-reqresp_open64"), env=fx3.env(FAKE_PROFILE_EXIT="2"))
    check(rc == 1 and fx3.state()["items"]["profile-reqresp_open64"]["attempts"] == 2, "a profile job that fails is run once more and recorded failed")


def test_check_texts(tmp):
    fx = Fix(tmp, "checks")
    fx.go("run", *items_arg("msgsize_iops", "drift-start"))
    d = fx.data()
    shutil.rmtree(os.path.join(d, "runs", "msgsize_iops"))
    rc, text = fx.check_cmd(d, "--group", "baseline,env")
    check(rc == 1 and "DATA msgsize_iops: ran, but runs/msgsize_iops/ is missing" in text, "an item that ran with its data gone is a problem")
    rc, text = fx.check_cmd(d)
    check(rc == 1 and "GAP" not in text.split("problems:")[0] and "not selected" in text, "the items outside the selection are `not selected`, not gaps")
    with open(os.path.join(d, "suite.json")) as f:
        doc = json.load(f)
    del doc["items"]["drift-start"]
    with open(os.path.join(d, "suite.json"), "w") as f:
        json.dump(doc, f)
    rc, text = fx.check_cmd(d, "--group", "env")
    check(rc == 1 and "GAP drift-start" in text, "an item the suite did not reach is a gap")
    with open(os.path.join(d, "suite.json"), "w") as f:
        f.write("{")
    check(fx.check_cmd(d)[0] == 2, "an unreadable state file is not a data directory")


def test_build_item(tmp):
    """The real commands of the `build` item (every other test passes --no-build): each starts a script of tools/ that sets its own build directory up, so none
    fails on a host that has not made the directory (a bare `ninja -C build/alloc` did). The counting build is made for real in a scratch directory."""
    m = sm.load()
    item = next(i for i in m.items if i["id"] == "build")
    for c in item["commands"]:
        words = [w for w in c.split() if "=" not in w.split("/")[0]]
        script = os.path.join(ROOT, words[0])
        check(words[0].startswith("tools/") and words[0].endswith(".sh") and os.access(script, os.X_OK),
              "the build item's command `%s` is an executable script of tools/ (it sets its directory up), not a bare build command" % c)
    if not (shutil.which("meson") and shutil.which("ninja")):
        print("SKIPPED (the real build of the counting library): meson or ninja is not installed")
        return
    alloc = next((c for c in item["commands"] if c.endswith("tools/alloc_build.sh")), None)
    check(alloc is not None, "the build item builds the counting library with tools/alloc_build.sh")
    if alloc is None:
        return
    bd = os.path.join(tmp, "alloc")
    env = dict(os.environ, ALLOC_BUILD_DIR=bd)
    for n in (1, 2):  # the second call finds the directory and builds nothing
        r = subprocess.run(["bash", "-c", alloc], cwd=ROOT, env=env, capture_output=True, text=True)
        lib = r.stdout.strip()
        check(r.returncode == 0 and lib == os.path.join(bd, "tests", "libmdp_count_allocs.so") and os.path.isfile(lib),
              "`%s` in a tree without build/alloc, call %d: exit %d, library %s: %s" % (alloc, n, r.returncode, lib, r.stderr[-300:]))


def test_quick_scale(tmp):
    """`--scale quick`: every item the full profile runs, each shortened as its kind allows, in a directory named for the scale, labelled on every file it makes; the runs of
    the sweeps take the runner's quick override, the profile jobs their short windows, the validation checks (no short form) run as at the full scale; a directory is never
    resumed at another scale; the smoke profile and the quick scale are exclusive."""
    fx = Fix(tmp, "quick")
    m = sm.load()
    pick = ("msgsize_iops", "drift-start", "validate-loss", "profile-reqresp_open1", "build", "env-capture")
    # plan: the scale in the head, the label, how each item is shortened, the quick run counts
    rc, out, err = fx.go("plan", "--scale", "quick", "--jobs", "1", "--with-validate")
    lines = out.splitlines()
    check(rc == 0 and "scale quick" in lines[0] and lines[1].startswith("label: QUICK SCALE: not results"), "plan names the scale and carries the label: %s" % lines[:2])
    row = {l.split()[1]: l for l in lines if l.split() and l.split()[0].isdigit()}
    check("run, quick" in row["msgsize_iops"] and "run, windows" in row["profile-reqresp_open1"] and "run, not shortened" in row["validate-loss"]
          and "run, nothing to shorten" in row["build"], "plan says how each kind of item is shortened")
    check("quick scale, not results" in out and "no short form" in out, "plan explains the scale and the items with no short form")
    rc, full, _e = fx.go("plan")
    check(rc == 0 and "scale" not in full.splitlines()[0] and "run, quick" not in full, "the full plan is as before")
    check(len(row) == len([l for l in full.splitlines() if l.split() and l.split()[0].isdigit()]), "the quick plan has the full plan's items, in the same order: %d" % len(row))
    for cmd in ("plan", "run", "preflight"):
        rc, _o, err = fx.go(cmd, "--profile", "smoke", "--scale", "quick")
        check(rc == 2 and "exclusive" in err, "`%s --profile smoke --scale quick` is refused as exclusive (exit %d)" % (cmd, rc))
    check(fx.data() is None, "a refused run makes no directory")
    rc, _o, err = fx.go("plan", "--scale", "fast")
    check(rc == 2, "an unknown scale is refused by the parser (exit %d)" % rc)
    # run a subset
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "1", *items_arg(*pick))
    check(rc == 0, "the quick scale runs a subset to the end (exit %d): %s" % (rc, (out + err)[-600:]))
    d = fx.data()
    check(d is not None and d.endswith("-quick-1"), "the directory is named for the scale: %s" % d)
    st = fx.state(d)
    check(st["scale"] == "quick" and st["profile"] == "full" and st["label"].startswith("QUICK SCALE: not results"), "suite.json records the scale and the label: %s %s" % (st["scale"], st["label"]))
    form = {k: v.get("shortened") for k, v in st["items"].items() if v["outcome"] == sm.RAN}
    check(form == {"build": "-", "env-capture": "-", "msgsize_iops": "quick", "drift-start": "quick", "validate-loss": "none", "profile-reqresp_open1": "windows"}, "each item records how it was shortened: %s" % form)
    for k in ("msgsize_iops", "drift-start"):
        cmds = open(os.path.join(d, "items", k, "command.txt")).read().splitlines()
        check(cmds and all("--quick" in c.split() and "--smoke" not in c.split() for c in cmds), "%s runs the runner with --quick: %s" % (k, cmds))
        check(st["items"][k]["runs"] == sm.run_count(m, m.item(k), scale="quick"), "%s took its quick run count: %s" % (k, st["items"][k]["runs"]))
    with open(os.path.join(d, "items", "validate-loss", "command.txt")) as f:
        vc = f.read()
    check("--quick" not in vc and "--smoke" not in vc, "a validation check has no short form and is run as it is: %s" % vc.strip())
    with open(fx.plog) as f:
        takes = f.read().splitlines()
    ready = st["preflight"]["state"]["ready"]["perf"]
    check((len(takes) == 1) == ready and all(t.endswith("--smoke") for t in takes), "the profile job took one take, with the short windows: %s" % takes)
    for name in ("preflight.txt",):
        with open(os.path.join(d, name)) as f:
            check(f.readline().startswith("label: QUICK SCALE: not results"), "%s carries the label" % name)
    with open(os.path.join(d, "env", "power-state.txt")) as f:
        check(f.readline().startswith("# label: QUICK SCALE: not results"), "a capture of the host carries the label")
    rc, text = fx.check_cmd(d, "--group", "env,baseline")
    check("scale quick" in text.splitlines()[0] and "QUICK SCALE: not results" in text.splitlines()[0], "check names the scale and carries the label: %s" % text.splitlines()[0][:160])
    # the retake command of an item that did not run keeps the scale
    check(sm.retake_command(m.item("msgsize_iops"), "quick").split().count("--quick") == 1 and "--quick" not in sm.retake_command(m.item("msgsize_iops")), "the retake command of a quick directory is quick")
    # resume: the same scale (named or not) goes on, another one is refused
    n_runs = len(fx.invocations())
    rc, out, err = fx.go("run", "--resume", d, "--scale", "quick", "--jobs", "1", *items_arg(*pick))
    check(rc == 0 and " start (" not in out and len(fx.invocations()) == n_runs, "a resume at the same scale starts nothing (exit %d)" % rc)
    rc, out, err = fx.go("run", "--resume", d, *items_arg(*pick))
    check(rc == 0 and " start (" not in out, "a resume that names no scale takes the directory's (exit %d)" % rc)
    rc, out, err = fx.go("run", "--resume", d, "--scale", "full")
    check(rc == 2 and "scale quick, now full" in err, "a resume at the full scale of a quick directory is refused (exit %d): %s" % (rc, err[:200]))
    rc, out, err = fx.go("run", *items_arg("msgsize_iops"))
    full = fx.data(0)
    check(rc == 0 and full != d and not full.endswith("-quick-1") and fx.state(full)["scale"] == "full", "a run that names no scale is a full-scale directory: %s" % full)
    rc, out, err = fx.go("run", "--resume", full, "--scale", "quick")
    check(rc == 2 and "scale full, now quick" in err, "a resume at the quick scale of a full directory is refused (exit %d): %s" % (rc, err[:200]))
    rc, _o, err = fx.go("run", "--resume", d, "--profile", "smoke")
    check(rc == 2, "a resume under the smoke profile of a quick directory is refused (exit %d)" % rc)


def test_quick_points_and_lanes(tmp):
    """Quick points that can give a record in the quick window, and a profile job in a lane. The points are read from the manifest (no process, no clock): a point whose
    parameter is a time is shorter than the window, raw UDP from several senders is not taken, and every sweep entry the suite takes at the quick scale has exactly one value."""
    from lib import runner
    m = sm.load()
    window = runner.QUICK["duration_s"]
    quick = {i["id"]: [sm.quick_only(e) for e in i["runs"]] for i in m.items if i["kind"] == "sweep"}
    check(quick["reqresp_outage"] == [["value=0.5", "repeat=1"]], "the quick point of the outage sweep is the outage that ends inside the window: %s" % quick["reqresp_outage"])
    outage = {str(list(r["vary"].values())[0]) for e in m.item("reqresp_outage")["runs"] for r in sm.selected_runs(sm.quick_entry(e))}
    check(outage == {"0.5"} and 0.5 < window, "every run of it has an outage (%s s) shorter than the quick window (%g s)" % (sorted(outage), window))
    check(quick["peers_iops-udp_mmsg"] == [["variant=udp_mmsg", "value=1", "repeat=1"]] and quick["topology_iops-baselines"] == [["variant=tcp_framed,udp_mmsg", "value=1:1", "repeat=1"]],
          "raw UDP is taken at one sender at the quick scale: %s %s" % (quick["peers_iops-udp_mmsg"], quick["topology_iops-baselines"]))
    for ident, items in quick.items():
        for e, only in zip(m.item(ident)["runs"], items):
            runs = sm.selected_runs(sm.quick_entry(e)) or []
            values = {str(list(r["vary"].values())[0]) for r in runs}
            check(len(values) == 1 and all(r["repeat"] == 1 for r in runs), "%s: the quick form of an entry is one value and its first repeat: %s" % (ident, sorted(values)))
    # `run` decides an item by the rules `plan` shows: of the profile jobs the quick scale takes the named subset and no other
    fx0 = Fix(tmp, "quick-profile-jobs")
    rc, out, err = fx0.go("plan", "--scale", "quick", "--jobs", "1")
    planned = sorted(l.split()[1] for l in out.splitlines() if l.split() and l.split()[0].isdigit() and l.split()[1].startswith("profile-") and "not selected" not in l)
    rc, out, err = fx0.go("run", "--scale", "quick", "--jobs", "1", "--group", "profile")
    took = sorted(k for k, v in fx0.state()["items"].items() if k.startswith("profile-") and v["outcome"] == sm.RAN)
    check(rc == 0 and len(planned) == 8 and took == planned, "the quick run takes the profile jobs the quick plan selects, %d of 32 (exit %d): plan %s, took %s" % (len(planned), rc, planned, took))
    check(all(v["outcome"] == sm.NOT_SELECTED for k, v in fx0.state()["items"].items() if k.startswith("profile-") and k not in planned), "the others are `not selected`")
    # a profile job in a lane is told it runs beside other items (so that it may share a lane narrower than its budget); alone it is not
    if len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the lane part): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        return
    fx = Fix(tmp, "lane-profile")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "profile-reqresp_open1"))
    check(rc == 0, "a parallel quick pass with a profile job runs (exit %d): %s" % (rc, (out + err)[-400:]))
    st = fx.state()
    prof = st["items"]["profile-reqresp_open1"]
    with open(fx.plog) as f:
        takes = f.read().splitlines()
    if prof["outcome"] == sm.RAN and takes:
        in_lane = prof["lane"] != "alone"
        check(in_lane and all("--parallel 2" in t.split(" --smoke")[-1] and t.endswith("--parallel 2") for t in takes), "a profile job in a lane gets --parallel 2: %s (lane %s)" % (takes, prof["lane"]))
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "1", *items_arg("profile-reqresp_open1"))
    with open(fx.plog) as f:
        alone = f.read().splitlines()[len(takes):]
    check(rc == 0 and alone and not any("--parallel" in t for t in alone), "a profile job taken alone is not given --parallel: %s" % alone)


def test_quick_budget(tmp):
    """The quick scale fits its budget by construction. The bound of `plan` is computed from the manifest's `[cost]` constants and the sweep files (no clock): the gate fails when the
    sequential bound is above `[quick] budget_s`. The selection is held against a second derivation from the sweep files: every sweep item, ONE point (the middle value of what each
    entry selects), every variant of it, the first repeat; the profile jobs are the named subset; the arithmetic of the bound is held against hand-computed items."""
    m = sm.load()
    st = dict(sm.EXAMPLE_STATE)
    running = [i for i in m.items if sm.item_status(m, i, st, "full", None, (), (), "quick")[0] == sm.RAN]
    per, total = suite_budget.sequential(m, running, None, "quick")
    check(total <= m.quick["budget_s"], "the sequential bound of the quick pass, %.0f s, is within the budget of %.0f s" % (total, m.quick["budget_s"]))
    pool, reserved = suite_schedule.example_cores()
    jobs = suite_schedule.default_jobs(pool)
    check(jobs == 4, "the default number of lanes of the canned host (23 cores a lane may take, 5 for each lane) is 4: %d" % jobs)
    sched = suite_schedule.make(running, jobs, pool, reserved, False)
    par = suite_budget.parallel(m, running, per, sched)
    check(par is not None and par <= total and par <= m.quick["budget_s"], "the bound of the default pass of the canned host, %s lanes, is %.0f s: within the budget of %.0f s and no larger than the sequential one" % (jobs, par or -1, m.quick["budget_s"]))
    text = sm.format_plan(m, st, scale="quick", jobs=jobs, pool=pool, reserved=reserved)
    check("upper bound of the pass" in text and "with --jobs 4:" in text and "the bound of this plan (--jobs 4) fits it" in text and "suite_cost.py bound --scale quick" in text,
          "plan prints the sequential bound, the bound of its lanes, the budget and the command that re-takes it")
    text1 = sm.format_plan(m, st, scale="quick", jobs=1, pool=pool, reserved=reserved)
    check("with --jobs 4 (the default of the quick scale on this host)" in text1 and "the bound of this plan (--jobs 1: sequential) fits it" in text1, "plan with --jobs 1 says what the default would give and holds its own bound to the budget")
    host = suite_schedule.host_cores()[0]
    hj = suite_schedule.default_jobs(host)
    hs = suite_schedule.make(running, hj, host, None, False) if hj > 1 else None
    hb = suite_budget.parallel(m, running, per, hs) if hs else total
    check(hb is not None and hb <= m.quick["budget_s"], "the bound of the default pass on this host (%d lanes), %.0f s, is within the budget" % (hj, hb or -1))
    check("upper bound of the pass" in sm.format_plan(m, st) and "budget of the quick scale" not in sm.format_plan(m, st), "the full plan prints the bound of the full pass and no budget")
    # the check has teeth: a manifest whose constants are ten times larger exceeds the budget
    big = sm.Manifest(m.path, dict(m.raw, cost={k: v * 10 for k, v in m.cost.items()}), open(m.path, "rb").read())
    over = suite_budget.sequential(big, running, None, "quick")[1]
    check(over > big.quick["budget_s"], "ten times the measured constants would exceed the budget (%.0f s): the test would fail" % over)
    # the selection, derived again from the sweep files
    sweeps = named = 0
    for i in m.items:
        if i["kind"] not in ("sweep", "drift"):
            continue
        for entry in i["runs"]:
            s = sm.sweep_of(entry["sweep"])
            only = sm.runner.parse_only(entry.get("only", []))
            planned = [r for r in sm.planner.expand(s) if sm.runner.selected(r, {k: v for k, v in only.items() if k == "variant"})]
            want_values = []
            for r in planned:
                v = list(r["vary"].values())[0]
                if (not only.get("value") or any(sm.runner.value_matches(t, v) for t in only["value"])) and v not in want_values:
                    want_values.append(v)
            mid = want_values[len(want_values) // 2]
            expect = sorted((r["variant"], str(r["vary"])) for r in planned if list(r["vary"].values())[0] == mid and r["repeat"] == 1)
            got = sorted((r["variant"], str(r["vary"])) for r in sm.selected_runs(sm.quick_entry(entry)))
            if entry.get("quick_only") is not None:   # a point the manifest names itself (a middle point that cannot work in the quick window; held by test_quick_points_and_lanes)
                named += 1
                check(len(got) >= 1 and len({g[1] for g in got}) == 1 and got[0][1] != str({list(planned[0]["vary"])[0]: mid}), "%s/%s: the named quick point is one value, other than the middle (%s): %s" % (i["id"], entry["sweep"], mid, got))
                sweeps += 1
                continue
            check(got == expect and len({g[1] for g in got}) == 1 and len(got) >= 1, "%s/%s: the quick selection is the middle point (%s), every variant, repeat 1: %s" % (i["id"], entry["sweep"], mid, got))
            sweeps += 1
    check(sweeps >= 50 and named == 3, "every sweep entry of the manifest was held against the sweep files: %d, %d with a named quick point" % (sweeps, named))
    run_full = [i["id"] for i in m.items if sm.item_status(m, i, st)[0] == sm.RAN and i["kind"] != "profile"]
    run_quick = [i["id"] for i in running if i["kind"] != "profile"]
    check(run_full == run_quick, "every item the full profile runs, but the profile jobs, is run at the quick scale, in the same order (%d items)" % len(run_quick))
    prof = [i["id"] for i in running if i["kind"] == "profile"]
    check(len(prof) == 8 and all(sm.item_status(m, m.item(j), st, scale="quick")[0] == sm.RAN for j in prof)
          and sm.item_status(m, m.item("profile-reqresp_open1024_nohist"), st, scale="quick")[1] == "not selected (quick)", "the quick selection of the profile jobs is named: %s" % prof)
    check("only 8 of the 32 jobs are in the quick selection" in text, "plan names the profile jobs the quick scale does not take")
    # the arithmetic of the bound, by hand
    c = m.cost
    check(abs(suite_budget.sweep_item_seconds(m, m.item("msgsize_iops"), None, "quick")[0] - 6 * (1.0 + c["run_overhead_s"])) < 1e-9
          and suite_budget.sweep_item_seconds(m, m.item("msgsize_iops"), None, "quick")[1] == 6, "msgsize_iops at the quick scale: 6 runs of one window and the overhead")
    check(abs(suite_budget.sweep_item_seconds(m, m.item("reqresp_offered_load"), None, "quick")[0] - 3 * (1.0 + c["run_overhead_s"]) - 3 * (1.0 + c["calibration_overhead_s"])) < 1e-9,
          "reqresp_offered_load at the quick scale: 3 runs, each takes a closed-loop run of its point first")
    full = suite_budget.sweep_item_seconds(m, m.item("msgsize_iops"), None, "full")
    check(full[1] == 150 and abs(full[0] - 150 * (10.0 + c["run_overhead_s"])) < 1e-9, "msgsize_iops at the full scale: 150 runs of 10 s and the overhead")
    check(abs(suite_budget.item_seconds(m, m.item("reqresp_peer_restart"), None, "quick")[0] - (1.0 + c["run_overhead_s"] + 2.0 + c["restart_tail_s"])) < 1e-9,
          "a request/response run that restarts a peer adds the time the peer stays down (2 s) and the tail of what was in flight")
    check(abs(suite_budget.item_seconds(m, m.item("peer_restart_oneway"), None, "quick")[0] - (1.0 + c["run_overhead_s"] + c["process_overhead_s"] * 0 + 2.0)) < 1e-9, "a one-way run that restarts a peer adds only the time the peer stays down")
    check(abs(suite_budget.probe_seconds(m, m.item("eviction-probe"), "quick") - (2.0 + 12.0 + c["probe_overhead_s"])) < 1e-9
          and abs(suite_budget.probe_seconds(m, m.item("eviction-probe"), "full") - 3 * (2.0 + 12.0 + c["probe_overhead_s"])) < 1e-9, "the probe: one point at the quick scale, three at the full one")
    check(abs(suite_budget.profile_seconds(m, m.item("profile-oneway_cores4"), "full") - (c["profile_full_s"] + 2 * c["profile_short_s"])) < 1e-9
          and suite_budget.profile_seconds(m, m.item("profile-oneway_cores4"), "quick") == m.item("profile-oneway_cores4")["quick"]["seconds"], "a profile job: one take at the quick scale, the full take and two short ones at the full")
    # the runner's own quick override is the one the bound counts
    check((sm.runner.QUICK["duration_s"], sm.runner.QUICK["repeats"]) == (1.0, 1), "the runner's quick override is 1 s and 1 repeat")


# ----------------------------------------------------------------------------------------------------------------------------------- --jobs

def events_of(path):
    """[[kind, sweep, dir, ...]] of the stand-in runner's events, in the order they happened."""
    try:
        with open(path) as f:
            return [l.split() for l in f.read().splitlines()]
    except OSError:
        return []


def at(evs, kind, sweep, part="", last=False):
    """The index of the first (last) event of that kind for that sweep whose directory contains `part`; None when there is none."""
    got = [i for i, e in enumerate(evs) if e[0] == kind and e[1] == sweep and part in e[2 if kind == "end" else 2]]
    return (got[-1] if last else got[0]) if got else None


def test_suite_cost(tmp):
    """`suite_cost.py measure` reads the overhead of a run from its folder (the span of `plan.json` to `status.json` less the window, plus the set-up the runner does before
    `plan.json`) and `--check` fails when the manifest's constant is below it; `bound` prints the lines of `plan`."""
    import io as _io
    import suite_cost
    top = os.path.join(tmp, "cost_runs", "sweep_x")
    for n, over in (("a", 1.5), ("b", 1.6), ("c", 1.7), ("d", 1.8), ("e", 4.0)):
        d = os.path.join(top, n)
        os.makedirs(d)
        with open(os.path.join(d, "plan.json"), "w") as f:
            json.dump({"duration_s": 10.0, "drivers": [], "processes": [{"name": "req"}, {"name": "resp"}]}, f)
        with open(os.path.join(d, "status.json"), "w") as f:
            json.dump({"state": "complete"}, f)
        t = 1000000.0
        os.utime(os.path.join(d, "plan.json"), (t, t))
        os.utime(os.path.join(d, "status.json"), (t, t + 10.0 + over - suite_cost.SETUP_S))
    rows = suite_cost.measure([os.path.join(tmp, "cost_runs")])
    check(sorted(round(r[2], 3) for r in rows) == [1.5, 1.6, 1.7, 1.8, 4.0] and all(r[1] == 10.0 and r[3] == 2 for r in rows), "measure: the overhead of each run beyond its window: %s" % [round(r[2], 2) for r in rows])
    out = _io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = suite_cost.main(["measure", "--check", os.path.join(tmp, "cost_runs")])
    check(rc == 1 and "BELOW the 90th percentile" in out.getvalue(), "measure --check fails when the manifest's constant (3 s) is below the 90th percentile (4 s here): %s" % out.getvalue().strip()[:160])
    out = _io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = suite_cost.main(["bound", "--scale", "quick", "--jobs", "1"])
    m = sm.load()
    check(rc == 0 and "upper bound of the pass" in out.getvalue() and "budget of the quick scale: %s" % suite_budget.minutes(m.quick["budget_s"]) in out.getvalue(), "bound prints the lines of plan")


def test_schedule_pure(tmp):
    """The lanes and the order, by hand, on made-up hosts and made-up items: no process, no clock."""
    from lib import hostenv, suite_schedule as sc
    pool, left = sc.example_cores()
    # the canned host: 8 performance cores of two threads (CPUs 0-15) and 16 efficiency cores (16-31); the core of CPU 0 is left out: 7 + 16 = 23 cores
    check(len(pool) == 23 and left == (0, 1) and pool[0] == (2, 3) and pool[6] == (14, 15) and pool[7] == (16,), "the pool of the canned host: %s .. %s, left out %s" % (pool[:2], pool[-1], left))
    n, width, lanes = sc.make_lanes(pool, 4)
    check((n, width) == (4, 5), "4 lanes asked for: 4 lanes of 23 // 4 = 5 cores: %s" % ((n, width),))
    check(lanes[0] == [2, 3, 10, 11, 17, 21, 25] and lanes[1] == [4, 5, 12, 13, 18, 22, 26] and lanes[3] == [8, 9, 16, 20, 24, 28],
          "lane A is the cores of index 0, 4, 8, 12 and 16 of the pool, B those of 1, 5, ...: %s" % lanes)
    flat = [c for lane in lanes for c in lane]
    check(len(flat) == len(set(flat)) and 0 not in flat and 1 not in flat, "no CPU is in two lanes, the core of CPU 0 is in none")
    check(sc.make_lanes(pool, 30)[:2] == (23, 1), "30 lanes asked for: capped to the 23 cores of the pool, a lane of one core")
    check(sc.make_lanes([], 4)[0] == 0, "no pool, no lane")
    check(sc.default_jobs(pool) == 4 and sc.default_jobs(pool[:9]) == 1 and sc.default_jobs(pool[:10]) == 2 and sc.default_jobs(pool * 3) == sc.MAX_DEFAULT_LANES,
          "the default of the quick scale: one lane for 5 cores, none for fewer than 10, at most %d" % sc.MAX_DEFAULT_LANES)
    # a made-up sysfs: cores (0,1) (2,3) of one type and 4 5 6 7 of another; CPU 0's core is the one left out
    sysd = os.path.join(tmp, "sys_topology")
    for c, sib in ((0, "0-1"), (1, "0-1"), (2, "2-3"), (3, "2-3"), (4, "4"), (5, "5"), (6, "6"), (7, "7")):
        d = os.path.join(sysd, "devices", "system", "cpu", "cpu%d" % c, "topology")
        os.makedirs(d)
        with open(os.path.join(d, "thread_siblings_list"), "w") as f:
            f.write(sib + "\n")
    for kind, cpus in (("cpu_core", "0-3"), ("cpu_atom", "4-7")):
        os.makedirs(os.path.join(sysd, "devices", kind))
        with open(os.path.join(sysd, "devices", kind, "cpus"), "w") as f:
            f.write(cpus + "\n")
    old = os.environ.get("MDP_ENV_SYS")
    os.environ["MDP_ENV_SYS"] = sysd
    try:
        pool2, left2 = sc.host_cores(set(range(8)))
        check(pool2 == [(2, 3), (4,), (5,), (6,), (7,)] and left2 == (0, 1), "the cores of a hybrid host, performance cores first, CPU 0's core left out: %s %s" % (pool2, left2))
        pool3, left3 = sc.host_cores({2, 3, 4, 5, 6})  # a mask that has taken some CPUs away: only what the process may use
        check(pool3 == [(2, 3), (4,), (5,), (6,)] and left3 is None, "a mask without CPU 0 leaves nothing out: %s" % pool3)
    finally:
        if old is None:
            os.environ.pop("MDP_ENV_SYS")
        else:
            os.environ["MDP_ENV_SYS"] = old
    # what an item needs, from the sweep files
    m = sm.load()
    need = {i["id"]: sc.need_of(i) for i in m.items if i["kind"] in ("sweep", "profile")}
    check(need["msgsize_iops"] == 5 and need["profile-reqresp_cores1"] == 2 and need["reqresp_fairness_overload"] == 9 and need["cores_iops"] == sc.EVERYTHING,
          "a budget of 4 needs 5 cores (the runner's CPU too), 1 needs 2, 8 needs 9, `unrestricted` needs them all")
    import importlib.util
    spec = importlib.util.spec_from_file_location("profile_tool", os.path.join(ROOT, "tools", "profile", "profile.py"))
    sys.path.insert(0, os.path.join(ROOT, "tools", "profile"))
    sys.path.insert(0, os.path.join(ROOT, "tools", "collect"))
    pt = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pt)
    bad = []
    for name, cfg in sm.profile_configs().items():
        want = pt.pick_run(cfg)[1]["cpu_budget"] + 1
        item = next((i for i in m.items if i["kind"] == "profile" and i["job"] == name), None)
        if item is not None and sc.need_of(item) != want:
            bad.append((name, sc.need_of(item), want))
    check(not bad, "the need of every profile job is the budget of the plan the profile tool picks, plus one: %s" % bad)
    alone = {i["id"]: sc.kind_reason(i) for i in m.items}
    check(all(alone[i["id"]] for i in m.items if i["kind"] in ("build", "env", "validate", "probe", "drift")), "the kinds that look at the whole host run alone")
    check(alone["reqresp_rtt"] and "netns-1500" in alone["reqresp_rtt"] and alone["profile-reqresp_open1"] is None and alone["msgsize_iops"] is None,
          "an item that needs a root step runs alone, a sweep and a job that needs only `perf` run in a lane")
    check(sc.kind_reason(m.item("cores_iops-original"), True) == "builds the original" and sc.kind_reason(m.item("cores_iops-original"), False) is None,
          "an item that runs the original and would build it runs alone, one given the program does not")
    # the order, by hand: b (alone), s1 x, s2 y, s3 x, p (a profile job), d (alone)
    items = [{"id": "b", "kind": "build"}, {"id": "s1", "kind": "sweep", "runs": [{"sweep": "x"}]}, {"id": "s2", "kind": "sweep", "runs": [{"sweep": "y"}]},
             {"id": "s3", "kind": "sweep", "runs": [{"sweep": "x", "dir": "noise"}]}, {"id": "p", "kind": "profile"}, {"id": "d", "kind": "drift", "runs": [{"sweep": "x"}]}]
    al = {"b": "build", "s1": None, "s2": None, "s3": None, "p": None, "d": "drift"}
    deps = sc.dependencies(items, al)
    check(deps == {"b": None, "s1": ["b"], "s2": ["b"], "s3": ["b", "s1"], "p": ["b", "s1", "s2", "s3"], "d": None},
          "an alone item waits for every item before it; the others for the last alone item, an earlier item of the same sweep (also in another folder), and a profile job for every sweep: %s" % deps)
    seg = sc.segments(items, al, deps, 2)
    check(seg == [("s1", "p", 4, 3, 3)], "one stretch of 4 items, the chain s1 -> s3 -> p is 3 long, so at least 3 rounds of 2: %s" % seg)
    check(sc.segments(items, al, deps, 1)[0][4] == 4, "with one lane the rounds are the items: 4")
    # the plan's table for the same schedule: the refusal when the pool is too small
    sched = sc.make([m.item("msgsize_iops")], 4, pool[:1], left)
    check(sched["refused"] and "room for 1 lane" in sched["refused"], "a pool of 1 core holds one lane, not two: %s" % sched["refused"])
    sched = sc.make([m.item("msgsize_iops"), m.item("cores_iops"), m.item("reqresp_fairness_overload"), m.item("drift-start")], 4, pool, left)
    check(sched["n"] == 4 and sched["info"]["cores_iops"]["alone"] is None and sched["info"]["cores_iops"]["over"] and sched["info"]["msgsize_iops"]["alone"] is None
          and not sched["info"]["msgsize_iops"]["over"] and sched["overcommitted"] == ["cores_iops", "reqresp_fairness_overload"] and sched["info"]["drift-start"]["after"] is None,
          "make: lanes, who is alone and why, who is too wide for a lane and runs in it anyway, who waits for whom: %s" % sched["overcommitted"])
    check(hostenv.format_cpulist(lanes[0]) == "2,3,10,11,17,21,25", "a lane is written as a CPU list for taskset")


def test_data_lock(tmp):
    """Items taken at the same time record into one state file: after many records from many threads the file is whole, valid at every reading, and holds every item."""
    import threading
    from lib import suite_data
    d = suite_data.Data(os.path.join(tmp, "locked"))
    d.new("h", "full", [], "label", "unoptimized", {"commit": "c"}, {}, [], {}, [])
    bad, stop = [], threading.Event()

    def reader():
        while not stop.is_set():
            try:
                with open(d.p("suite.json")) as f:
                    json.load(f)
            except ValueError as e:
                bad.append(str(e))

    def writer(k):
        for i in range(40):
            d.record("item%d" % k, outcome="running", step=i, text="x" * 200)
        d.record("item%d" % k, outcome="ran")
    rd = threading.Thread(target=reader)
    rd.start()
    ws = [threading.Thread(target=writer, args=(k,)) for k in range(12)]
    for w in ws:
        w.start()
    for w in ws:
        w.join()
    stop.set()
    rd.join()
    st = json.load(open(d.p("suite.json")))
    check(bad == [], "the state file was valid at every reading while 12 threads recorded: %s" % bad[:2])
    check(sorted(st["items"]) == sorted("item%d" % k for k in range(12)) and all(v["outcome"] == "ran" and v["step"] == 39 for v in st["items"].values()), "every item is whole in the file")
    check(not os.path.exists(d.p("suite.json.tmp")), "no temporary file is left")


def test_jobs_refusals_and_plan(tmp):
    fx = Fix(tmp, "jobs-refuse")
    for cmd in ("plan", "run", "preflight", "all"):
        rc, _o, err = fx.go(cmd, "--jobs", "2")
        check(rc == 2 and "refused at the full scale" in err and "--scale quick or --profile smoke" in err, "`%s --jobs 2` at the full scale is refused with the reason (exit %d): %s" % (cmd, rc, err[:200]))
    rc, _o, err = fx.go("run", "--jobs", "0", "--scale", "quick")
    check(rc == 2 and "at least 1" in err, "--jobs 0 is refused (exit %d)" % rc)
    rc, _o, err = fx.go("run", "--jobs", "-3", "--profile", "smoke")
    check(rc == 2, "a negative number of jobs is refused (exit %d)" % rc)
    check(fx.data() is None, "a refused run makes no directory")
    rc, out, err = fx.go("plan")
    check(rc == 0 and "jobs" not in out.splitlines()[0] and "lanes of" not in out and "lane A" not in out, "a plan with no --jobs at the full scale is as before")
    rc, out1, err = fx.go("plan", "--jobs", "1")
    check(rc == 0 and out1 == out, "--jobs 1 is the default at the full scale: the same plan")
    rc, out, err = fx.go("plan", "--scale", "quick", "--jobs", "1")
    check(rc == 0 and "jobs" not in out.splitlines()[0] and "lanes of" not in out and "lane A" not in out, "`--jobs 1` at the quick scale: one item at a time, no lanes")
    if len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the rest of the jobs refusals and plan): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        return
    rc, out, err = fx.go("plan", "--scale", "quick", "--jobs", "2", *items_arg("build", "drift-start", "msgsize_iops", "msgsize_bulk", "cores_iops", "profile-reqresp_open1"))
    lines = out.splitlines()
    check(rc == 0 and "scale quick  jobs 2" in lines[0] and lines[1].startswith("label: QUICK SCALE: not results; PARALLEL x2: not results"), "plan names the jobs and carries the label: %s" % lines[:2])
    header = next(l for l in lines if l.startswith("no "))
    check(" lane " in header and " after " in header, "the table has the lane and after columns: %s" % header)
    row = {l.split()[1]: l for l in lines if l.split() and l.split()[0].isdigit()}
    check("alone: builds with every core" in row["build"] and "lane (5 cores)" in row["msgsize_iops"] and "drift-start" in row["msgsize_iops"]
          and "lane (every core, shared)" in row["cores_iops"] and "every sweep before it" in row["profile-reqresp_open1"], "plan says per item: alone and why, the lane, what it waits for")
    check("jobs 2: 2 lanes of " in out and "  lane A  CPUs " in out and "  lane B  CPUs " in out and "parallel numbers are never results" in out, "plan lists the lanes and says the numbers are not results")
    rc, out, err = fx.go("preflight", "--scale", "quick", "--jobs", "2")
    check(rc == 0 and "PARALLEL x2: not results" in out, "preflight carries the label of a parallel pass (exit %d)" % rc)
    rc, out, err = fx.go("plan", "--scale", "quick", "--jobs", "200")
    check(rc == 0 and "capped to" in out and "lanes of" in out, "more jobs than the pool holds are capped, and plan says so")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "msgsize_bulk"), no_build=False)
    check(rc == 2 and "the programs must be built before" in err and fx.data() is None, "the lanes' runners build nothing: without the item `build` or --no-build the run is refused (exit %d): %s" % (rc, err[:200]))


def test_parallel_run(tmp):
    """Two lanes, the stand-in runner: items run at the same time on CPUs of their own, and in the order that matters; nothing reads a clock: the stand-in runner's events are
    ordered by their writing, and two items that must overlap wait for each other (a deadlock, ended after a bound, when the suite runs them one at a time)."""
    from lib import suite_schedule as sc
    if len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the parallel runs): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        return
    allcpus = ",".join(str(c) for c in sorted(os.sched_getaffinity(0)))
    # one run: the guard's start, three sweeps (two must overlap), a sweep that needs every core, the guard's end
    fx = Fix(tmp, "par")
    ev = os.path.join(fx.root, "events")
    pick = ("drift-start", "msgsize_iops", "msgsize_bulk", "reqresp_loss", "cores_iops", "drift-end")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg(*pick), env=fx.env(FAKE_EVENTS=ev, FAKE_RENDEZVOUS="msgsize_iops,msgsize_bulk", FAKE_SLOW="msgsize_iops,cores_iops"))
    check(rc == 0, "a parallel quick pass runs to the end (exit %d): %s" % (rc, (out + err)[-600:]))
    d = fx.data()
    check(d is not None and d.endswith("-quick-par2-1"), "the directory name carries the scale and the jobs: %s" % d)
    st = fx.state(d)
    check(st["jobs"] == 2 and st["jobs_requested"] == 2 and st["scale"] == "quick" and len(st["lanes"]) == 2, "suite.json records the jobs and the lanes: %s %s" % (st["jobs"], st["lanes"]))
    check(st["label"].startswith("QUICK SCALE: not results; PARALLEL x2: not results"), "the label names the scale and the jobs: %s" % st["label"])
    lanes = st["lanes"]
    flat = [c for lane in lanes for c in lane]
    check(len(flat) == len(set(flat)) and 0 not in flat and set(flat) <= set(os.sched_getaffinity(0)) and len(lanes[0]) == len(lanes[1]), "the lanes are disjoint, equal, inside the CPUs the suite may use, and without CPU 0: %s" % lanes)
    it = st["items"]
    check({k: it[k]["lane"] for k in pick} == {"drift-start": "alone", "msgsize_iops": it["msgsize_iops"]["lane"], "msgsize_bulk": it["msgsize_bulk"]["lane"], "reqresp_loss": it["reqresp_loss"]["lane"],
                                              "cores_iops": it["cores_iops"]["lane"], "drift-end": "alone"} and {it["msgsize_iops"]["lane"], it["msgsize_bulk"]["lane"]} == {"A", "B"}
          and it["cores_iops"]["lane"] in ("A", "B"),
          "the kinds that run alone are alone, the sweeps are in lanes (the two that overlapped in different ones), and `cores_iops`, which needs more cores than a lane has, runs in one: %s" % {k: it[k]["lane"] for k in pick})
    for k in ("msgsize_iops", "msgsize_bulk", "reqresp_loss", "cores_iops"):
        check(it[k]["cpus"] == lanes["AB".index(it[k]["lane"])], "%s records the CPUs of its lane" % k)
    check(all(it[k]["outcome"] == sm.RAN for k in pick), "every item ran")
    evs = events_of(ev)
    # CPUs: what the runner saw is the lane (or all CPUs when alone), and the runner was told it runs beside others only in a lane
    for k, sweep, part in (("msgsize_iops", "msgsize_iops", "/runs"), ("msgsize_bulk", "msgsize_bulk", "/runs"), ("reqresp_loss", "reqresp_loss", "/runs"), ("cores_iops", "cores_iops", "/runs")):
        e = evs[at(evs, "start", sweep, part)]
        check(e[3] == ",".join(str(c) for c in it[k]["cpus"]) and e[4] == "2", "%s's runner had the lane's CPUs and --parallel 2: %s" % (k, e[3:]))
    for sweep, part in (("msgsize_iops", "/drift/start"), ("msgsize_iops", "/drift/end")):
        e = evs[at(evs, "start", sweep, part)]
        check(e[3] == allcpus and e[4] == "1", "an item that runs alone has every CPU and no --parallel: %s %s" % (sweep, e[3:]))
    # order: the start of the guard first, every sweep after it, the end of the guard last
    check(at(evs, "end", "msgsize_iops", "/drift/start") < min(at(evs, "start", s, "/runs") for s in ("msgsize_iops", "msgsize_bulk", "reqresp_loss")), "the guard's start ends before any sweep starts")
    check(all(at(evs, "end", s, "/runs", last=True) < at(evs, "start", "msgsize_iops", "/drift/end") for s in ("msgsize_iops", "msgsize_bulk", "reqresp_loss", "cores_iops")), "the guard's end starts after everything has ended")
    # the runs of a lane are flagged parallel_override (cores_iops, wider than a lane, runs in one)
    for k, sweep in (("msgsize_iops", "msgsize_iops"), ("cores_iops", "cores_iops")):
        flagged = []
        base = os.path.join(d, "runs", sweep)
        for run in os.listdir(base):
            with open(os.path.join(base, run, "bench.json")) as f:
                flagged.append(any(x["flag"] == "parallel_override" for x in json.load(f)["flags"]))
        check(flagged and all(flagged), "%s: parallel_override on every run of a lane: %s" % (k, flagged))
    cmd = open(os.path.join(d, "items", "msgsize_iops", "command.txt")).read().split()
    check(cmd[:3] == ["taskset", "-c", ",".join(str(c) for c in it["msgsize_iops"]["cpus"])] and "--parallel" in cmd and cmd[cmd.index("--parallel") + 1] == "2" and "--no-build" in cmd,
          "the command of a lane is under taskset with --parallel and --no-build: %s" % cmd[:6])
    check(open(os.path.join(d, "items", "cores_iops", "command.txt")).read().startswith("taskset") and not open(os.path.join(d, "items", "drift-start", "command.txt")).read().startswith("taskset"),
          "an item wider than a lane is pinned to its lane, an item that runs alone is not")
    # the lines of the run: the format of a sequential run, the lane on the start line
    check(re.search(r"\[\d+/102\] msgsize_iops +start \(runs \d+, quick; lane [AB], CPUs [\d,]+\)", out) and re.search(r"\[\d+/102\] drift-start +start \(runs \d+, quick; alone\)", out),
          "the start lines say the lane or `alone`")
    for line in out.splitlines():
        if line.startswith("["):
            check(re.match(r"\[\d+/102\] \S+ +(start \(|ran|failed|not selected|ran before|not run)", line) is not None, "every line of the run is whole: %s" % line)
    rc2, text = fx.check_cmd(d)
    check(rc2 == 0 and text.rstrip().endswith("check: ok, exit 0") and "jobs 2" in text.splitlines()[0], "check accepts the directory and names the jobs: %s" % text.splitlines()[0][:160])
    with open(os.path.join(d, "preflight.txt")) as f:
        check(f.readline().startswith("label: QUICK SCALE: not results; PARALLEL x2: not results"), "preflight.txt carries the label")
    with open(os.path.join(d, "env", "power-state.txt")) if os.path.exists(os.path.join(d, "env", "power-state.txt")) else open(os.devnull) as f:
        first = f.readline()
        check(first == "" or first.startswith("# label: QUICK SCALE: not results; PARALLEL x2"), "a capture carries the label")
    # a second run over it does nothing; it keeps the jobs; another number of jobs is refused
    n_inv = len(fx.invocations())
    rc, out, err = fx.go("run", "--resume", d, *items_arg(*pick))
    check(rc == 0 and " start (" not in out and len(fx.invocations()) == n_inv, "a resume with no --jobs takes the directory's and starts nothing (exit %d)" % rc)
    rc, out, err = fx.go("run", "--resume", d, "--jobs", "2", *items_arg(*pick))
    check(rc == 0 and " start (" not in out, "a resume with the same --jobs is accepted (exit %d)" % rc)
    rc, out, err = fx.go("run", "--resume", d, "--jobs", "3")
    check(rc == 2 and "jobs 2, now 3" in err, "a resume with another number of jobs is refused (exit %d): %s" % (rc, err[:200]))
    rc, out, err = fx.go("run", "--resume", d, "--jobs", "1")
    check(rc == 2 and "jobs 2, now 1" in err, "a resume of a parallel directory as a sequential one is refused (exit %d)" % rc)
    rc, out, err = fx.go("run", *items_arg("msgsize_iops"), "--scale", "quick", "--jobs", "1")
    seq = fx.data(0)
    check(rc == 0 and not os.path.basename(seq).count("-par"), "a run with no --jobs is a sequential directory: %s" % seq)
    rc, out, err = fx.go("run", "--resume", seq, "--jobs", "2")
    check(rc == 2 and "jobs 1, now 2" in err, "a resume of a sequential directory with --jobs is refused (exit %d): %s" % (rc, err[:200]))

    # a sweep that is taken again as a noise take waits for its reference take; a profile job waits for every sweep, and the selection is made before it
    fx = Fix(tmp, "par-order")
    ev = os.path.join(fx.root, "events")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "noise-take-b", "loss_wide", "profile-reqresp_open1"),
                         env=fx.env(FAKE_EVENTS=ev, FAKE_SLOW="msgsize_iops,loss_wide", FAKE_SLOW_PROFILE="1"))
    check(rc == 0, "the order run ends (exit %d): %s" % (rc, (out + err)[-400:]))
    evs = events_of(ev)
    take_b = [i for i, e in enumerate(evs) if e[0] == "start" and "/noise/take-b" in e[2]]
    check(take_b and at(evs, "end", "msgsize_iops", "/runs") < take_b[0], "a noise take starts after the end of its reference take")
    ends_noise = [i for i, e in enumerate(evs) if e[0] == "end" and "/noise/take-b" in e[2]]
    prof = [i for i, e in enumerate(evs) if e[0] == "start" and e[1].startswith("profile:")]
    check(prof and prof[0] > max(ends_noise) and prof[0] > at(evs, "end", "loss_wide", "/runs"), "a profile job starts after every sweep before it has ended")
    stt = fx.state()
    check(stt["auto_items"] is not None and stt["items"]["profile-reqresp_open1"]["outcome"] == sm.RAN, "the profile selection was made, once, before the jobs")
    check(stt["items"]["profile-reqresp_open1"]["lane"] in ("A", "B") and stt["items"]["profile-reqresp_open1"]["cpus"] in stt["lanes"], "a profile job runs in a lane")
    prof_ev = evs[prof[0]]
    check(prof_ev[3] == ",".join(str(c) for c in stt["items"]["profile-reqresp_open1"]["cpus"]), "its tool had the lane's CPUs: %s" % prof_ev[3])

    # a failed item is recorded and the others go on, the one that waits for it too
    fx = Fix(tmp, "par-fail")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "msgsize_bulk", "noise-take-b"), env=fx.env(FAKE_FAIL="msgsize_iops"))
    st = fx.state()["items"]
    check(rc == 1 and st["msgsize_iops"]["outcome"] == sm.FAILED and st["msgsize_iops"]["attempts"] == 2, "a failed item is recorded after its two attempts (exit %d)" % rc)
    check(st["msgsize_bulk"]["outcome"] == sm.RAN and st["noise-take-b"]["outcome"] in (sm.RAN, sm.FAILED), "the other items went on")
    check("FAILED msgsize_iops" in out and "check: FAIL" in out, "the end of the run lists the failed item")
    rc, out, err = fx.go("run", "--resume", fx.data())
    check(rc in (0, 1) and fx.state()["items"]["msgsize_bulk"]["outcome"] == sm.RAN, "a resume retries what failed (exit %d)" % rc)

    # a neighbour flag: kept (no set-aside) in a lane, the whole rule for an item that runs alone
    fx = Fix(tmp, "par-flag")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "cores_iops"), env=fx.env(FAKE_FLAG_ONCE="msgsize_iops"))
    st = fx.state()["items"]
    check(rc == 0 and st["msgsize_iops"]["aside"] == [] and len(st["msgsize_iops"]["flagged"]) == 1 and st["msgsize_iops"]["flagged"][0]["flags"] == ["noisy_neighbour"]
          and [x[0] for x in fx.invocations()].count("msgsize_iops") == 1, "in a lane a neighbour flag sets nothing aside: the run stays flagged, left out of the report, taken once: %s" % {k: st["msgsize_iops"].get(k) for k in ("aside", "flagged")})
    fx = Fix(tmp, "par-flag-alone")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("drift-start", "msgsize_iops"), env=fx.env(FAKE_FLAG_ONCE="msgsize_iops"))
    st = fx.state()["items"]
    check(rc == 0 and len(st["drift-start"]["aside"]) == 1 and "flagged" not in st["drift-start"] and [x[0] for x in fx.invocations()].count("msgsize_iops") == 3,
          "an item that runs alone keeps the whole rule: the flagged run is set aside and taken again once: %s" % st["drift-start"].get("aside"))
    fx_alone = fx
    other = os.path.join(fx_alone.data(), "runs")
    check(os.path.isdir(other), "the data of the retake is in the directory")

    # an item that fails only because it shares the host: taken again alone at the end, recorded and listed; one that fails alone too stays a failure
    fx = Fix(tmp, "par-retake")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "msgsize_bulk"), env=fx.env(FAKE_FAIL_PARALLEL="msgsize_iops"))
    st = fx.state()["items"]
    check(rc == 0 and st["msgsize_iops"]["outcome"] == sm.RAN and st["msgsize_iops"].get("retaken_alone") in ("A", "B") and "exit 1" in st["msgsize_iops"]["first_failure"]
          and st["msgsize_iops"]["text"].startswith("failed in lane ") and "taken again alone" in out and "ran when taken again alone" in out and "msgsize_iops" in out.split("ran when taken again alone")[1].splitlines()[0],
          "an item that fails in a lane is taken again alone, and it ran: recorded and listed (exit %d): %s" % (rc, {k: st["msgsize_iops"].get(k) for k in ("outcome", "retaken_alone", "first_failure", "text")}))
    check(fx.state()["items"]["msgsize_iops"]["lane"] == "alone" and os.path.isdir(os.path.join(fx.data(), "aside")) and fx.check_cmd(fx.data())[0] == 0, "the retake ran alone, the first data is under aside/, check accepts the directory")
    fx = Fix(tmp, "par-retake-fails")
    rc, out, err = fx.go("run", "--scale", "quick", "--jobs", "2", *items_arg("msgsize_iops", "msgsize_bulk"), env=fx.env(FAKE_FAIL="msgsize_iops"))
    st = fx.state()["items"]
    check(rc == 1 and st["msgsize_iops"]["outcome"] == sm.FAILED and not st["msgsize_iops"].get("retaken_alone") and st["msgsize_bulk"]["outcome"] == sm.RAN and "FAILED msgsize_iops" in out,
          "an item that fails alone too is a failure (exit %d)" % rc)
    # the default number of lanes of the quick scale: no --jobs, the programs given: parallel; --jobs 1: one at a time; the full scale: one at a time
    fx = Fix(tmp, "par-default")
    rc, out, err = fx.go("run", "--scale", "quick", *items_arg("msgsize_iops", "msgsize_bulk"))
    d = fx.data()
    st = fx.state(d) if d else {}
    n = st.get("jobs", 0)
    check(rc == 0 and d is not None and n >= 2 and n <= sc.MAX_DEFAULT_LANES and d.endswith("-quick-par%d-1" % n) and len(st["lanes"]) == n and st["jobs_requested"] == n
         , "at the quick scale `--jobs` defaults to one lane for each 5 cores of the host (%d lanes here), without a flag: %s" % (n, d))
    fx = Fix(tmp, "par-default-build")
    rc, out, err = fx.go("run", "--scale", "quick", *items_arg("msgsize_iops", "msgsize_bulk"), no_build=False)
    d = fx.data()
    check(rc == 0 and d is not None and d.endswith("-quick-1") and fx.state(d)["jobs"] == 1,
          "the default is one item at a time when the lanes' runners could not be given programs (no item `build`, no --no-build): %s" % d)
    # the smoke profile takes --jobs too
    fx = Fix(tmp, "par-smoke")
    rc, out, err = fx.go("run", "--profile", "smoke", "--jobs", "2")
    d = fx.data()
    check(rc == 0 and d is not None and d.endswith("-smoke-par2-1") and fx.state(d)["label"].startswith("SMOKE: not results; PARALLEL x2: not results"),
          "the smoke profile in parallel: the name and the label (exit %d): %s" % (rc, (d, (out + err)[-300:])))
    check(fx.check_cmd(d)[0] == 0, "check accepts it")


def test_parallel_interrupt(tmp):
    """A parallel run stopped by SIGTERM (exit 130, the state saved, the item that was running is `interrupted`) goes on with --resume and the directory's lanes."""
    if len(os.sched_getaffinity(0)) < 12:
        print("SKIPPED (the parallel interrupt): two lanes of 5 cores and the core of CPU 0 need 12 CPUs, this host has %d" % len(os.sched_getaffinity(0)))
        return
    fx = Fix(tmp, "par-int")
    pick = ("msgsize_iops", "msgsize_bulk", "reqresp_loss")
    p = subprocess.Popen([sys.executable, SUITE_PY, "run", "--scale", "quick", "--jobs", "2"] + items_arg(*pick) + fx.common(), env=fx.env(FAKE_HANG_SWEEP="msgsize_bulk"),
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    for _ in range(1200):  # a bound on the wait, not a verdict: the stand-in runner says when it is hanging
        if os.path.exists(fx.rlog + ".hung") or p.poll() is not None:
            break
        time.sleep(0.05)
    check(os.path.exists(fx.rlog + ".hung"), "the stand-in runner hangs in one lane")
    for _ in range(600):  # the item in the other lane ends by itself
        try:
            if fx.state().get("items", {}).get("msgsize_iops", {}).get("outcome") == sm.RAN:
                break
        except (OSError, ValueError):
            pass
        time.sleep(0.05)
    p.send_signal(signal.SIGTERM)
    out, _ = p.communicate(timeout=120)
    check(p.returncode == 130 and "run --resume" in out, "SIGTERM saves the state and exits 130 with the way on (exit %s): %s" % (p.returncode, out[-300:]))
    d = fx.data()
    st = fx.state(d)
    its = {k: v["outcome"] for k, v in st["items"].items()}
    check(its["msgsize_bulk"] == sm.INTERRUPTED and its["msgsize_iops"] == sm.RAN, "the interrupted item is `interrupted`, the finished one `ran`: %s" % its)
    check(fx.check_cmd(d)[0] == 1, "check does not accept an interrupted directory")
    lanes = st["lanes"]
    p = subprocess.run([sys.executable, SUITE_PY, "run", "--resume", d] + items_arg(*pick) + fx.common(), env=fx.env(), capture_output=True, text=True, timeout=300)
    st2 = fx.state(d)
    check(p.returncode == 0 and fx.check_cmd(d)[0] == 0 and st2["lanes"] == lanes and st2["jobs"] == 2, "the resume finishes it in the same lanes (exit %d): %s" % (p.returncode, (p.stdout + p.stderr)[-300:]))
    check(p.stdout.count("ran before") >= 1 and all(v["outcome"] == sm.RAN for k, v in st2["items"].items() if k in pick), "the resume skipped what ran and took the rest")



def main():
    if not shutil.which("setpriv"):
        print("SKIPPED: setpriv (util-linux) is not installed")
        return 0
    base = os.environ.get("TMPDIR")
    with tempfile.TemporaryDirectory(prefix="bench_suite_test_", dir=base) as tmp:
        for t in (test_smoke, test_kill_resume, test_all, test_interrupt, test_interrupt_command, test_validate_switch, test_failure, test_flagged, test_not_run, test_refusals, test_selection, test_selection_rule, test_profile_items,
                  test_check_texts, test_build_item, test_quick_scale, test_quick_points_and_lanes, test_quick_budget, test_suite_cost, test_schedule_pure, test_data_lock, test_jobs_refusals_and_plan, test_parallel_run,
                  test_parallel_interrupt):
            t(tmp)
    if failures:
        print("%d of %d checks failed" % (len(failures), checks[0]))
        return 1
    print("test_suite: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
