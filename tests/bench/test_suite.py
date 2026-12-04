#!/usr/bin/env python3
"""test_suite.py: the benchmark suite's collection phase (tools/bench/suite.py, `./run_benchmarks.sh run`), held without measuring anything: no assertion
reads a clock or the speed of the machine.

  * the smoke profile, whole, on the fixtures: the committed manifest's items that have a `smoke` entry, through the real runner (tools/bench/run.py
    --smoke) with the stand-in peer of tests/bench/fake_peer.py as every program and fake environment scripts, a stand-in for the harness validation
    and for the profile jobs; the directory it leaves is accepted by `check`, every run in it is flagged `smoke_override` and not eligible, every file
    carries the label, a second `run --resume` does nothing, `report` over the directory writes its report under the label, `all` is the three phases in one directory
  * with a stand-in runner (tests/bench/fake_runner.py: the runner's own planning, run folders of the same names, no process) and the committed manifest:
    a suite killed (SIGKILL) halfway and resumed, one stopped with SIGTERM (exit 130, state saved) and resumed, an item that fails (run twice, recorded, the suite goes on, retried by a resume), a flagged run set
    aside and taken again once (a neighbour, a change of the power state; not a dirty tree that was asked for), an item that stays flagged, an item that
    needs an environment the read-back does not confirm (not run, then taken once it is), an item a finding skips (and `--include-skipped`), the dirty
    tree, the manifest hash, the commit, the profile and the variants of a directory that is resumed, `--redo`, the variants filter, a group
  * the profile selection over synthetic runs (the point with the least headroom, a point a fixed job already profiles, a sweep without runs) and the
    auto job's execution; the profile items' takes
  * the real commands of the `build` item: each is a script that sets its own directory up, the counting build is made in a scratch directory twice
  * `--scale quick` (the sweeps with the runner's quick override, the profile jobs with their short windows, the validation checks as they are; the label, the name and the
    state file; the resume refusals; exclusive with the smoke profile; the plan's text)
  * `check` over a directory with data missing, an item the suite did not reach, and a directory that is none

Counts, names and exit statuses only.
"""
import contextlib
import io
import json
import os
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
from lib import suite_manifest as sm, suite_select as ss  # noqa: E402

SUITE_PY = os.path.join(ROOT, "tools", "bench", "suite.py")
FAKE_RUNNER, FAKE_VALIDATE, FAKE_PROFILE = (os.path.join(HERE, n) for n in ("fake_runner.py", "fake_validate.py", "fake_profile.py"))
failures = []
checks = [0]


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

    def common(self, fake_runner=True, validate=True):
        a = ["--env-dir", self.lab.env, "--repo", self.lab.repo, "--out-root", self.out, "--noise-seconds", "0.01", "--no-build", "--peer", tr.FAKE,
             "--bench-dir", self.bin, "--tool", "profile.py=" + FAKE_PROFILE]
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
    rc, out, err = fx.go("run", "--profile", "smoke", "--runner-arg=--no-record", "--runner-arg=--noise-seconds", "--runner-arg=0.05", fake_runner=False,
                         env=fx.env(fake_proc=False))
    check(rc == 0, "the smoke profile runs to the end on the fixtures (exit %d): %s" % (rc, (out + err)[-800:]))
    d = fx.data()
    check(d is not None and d.endswith("-smoke-1"), "the directory is named for the label, the commit and the smoke profile: %s" % d)
    st = fx.state(d)
    ran = sorted(k for k, v in st["items"].items() if v["outcome"] == sm.RAN)
    want = ["build", "drift-end", "drift-start", "env-capture", "msgsize_iops", "profile-reqresp_open1", "reqresp_loss", "reqresp_outstanding_mtu9000", "validate-placement"]
    check(ran == want, "the items with a smoke entry ran, no other: %s" % ran)
    check(all(v["outcome"] == sm.NOT_SELECTED for k, v in st["items"].items() if k not in want), "every other item is `not selected`")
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
    # --redo takes an item again: its runs go to aside/
    before = st["items"]["msgsize_iops"]["run_folders"]
    rc4, out4, _ = fx.go("run", "--resume", d, "--redo", "msgsize_iops", "--runner-arg=--no-record", fake_runner=False, env=fx.env(fake_proc=False))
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
    check(st["msgsize_iops"]["outcome"] == sm.RAN and st["msgsize_bulk"]["outcome"] == "running", "the interrupted item is `running`, the finished one `ran`: %s" % {k: v["outcome"] for k, v in st.items()})
    p = subprocess.run([sys.executable, SUITE_PY, "run", "--resume", d] + items_arg(*SOME) + fx.common(), env=fx.env(), capture_output=True, text=True, timeout=300)
    check(p.returncode == 0 and fx.check_cmd(d)[0] == 0, "the resume finishes it (exit %d)" % p.returncode)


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
    rc, out, err = fx.go("plan", "--scale", "quick")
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
    rc, out, err = fx.go("run", "--scale", "quick", *items_arg(*pick))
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
    check((len(takes) == 3) == ready and all(t.endswith("--smoke") for t in takes), "the profile job's takes ran with the short windows: %s" % takes)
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
    rc, out, err = fx.go("run", "--resume", d, "--scale", "quick", *items_arg(*pick))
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


def main():
    if not shutil.which("setpriv"):
        print("SKIPPED: setpriv (util-linux) is not installed")
        return 0
    base = os.environ.get("TMPDIR")
    with tempfile.TemporaryDirectory(prefix="bench_suite_test_", dir=base) as tmp:
        for t in (test_smoke, test_kill_resume, test_all, test_interrupt, test_failure, test_flagged, test_not_run, test_refusals, test_selection, test_selection_rule, test_profile_items,
                  test_check_texts, test_build_item, test_quick_scale):
            t(tmp)
    if failures:
        print("%d of %d checks failed" % (len(failures), checks[0]))
        return 1
    print("test_suite: %d checks passed" % checks[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
